#include "audio_engine.h"

#include <math.h>
#include <string.h>

namespace {

constexpr float kBarCenterHz[VISUALIZER_BARS] = {
    110.0f, 220.0f, 350.0f, 520.0f, 780.0f, 1150.0f, 1750.0f, 2650.0f,
};

constexpr float kBarWeight[VISUALIZER_BARS] = {
    1.10f, 1.05f, 1.00f, 1.10f, 1.25f, 1.45f, 1.75f, 2.10f,
};

constexpr float kGainRampStep = 1.0f / 256.0f;
constexpr float kSilenceEpsilon = 0.0005f;
constexpr float kTwoPi = 6.2831853071795864769f;

}  // namespace

AudioEngine::AudioEngine(AudioSource& source)
    : source_(source), dsp_(static_cast<float>(AUDIO_SAMPLE_RATE)) {
  for (size_t b = 0; b < VISUALIZER_BARS; ++b) {
    const float omega = kTwoPi * kBarCenterHz[b] / static_cast<float>(AUDIO_SAMPLE_RATE);
    goertzelCoeffs_[b] = 2.0f * cosf(omega);
    barLevels_[b] = 0.0f;
  }
}

AudioEngine::~AudioEngine() {
  teardownI2s();
}

float AudioEngine::volumeToGain(uint8_t volumePct) {
  if (volumePct == 0) {
    return 0.0f;
  }
  const float v = static_cast<float>(volumePct) * 0.01f;
  return 0.15f * v + 0.85f * v * v;
}

void AudioEngine::teardownI2s() {
  if (txChan_ != nullptr) {
    i2s_channel_disable(txChan_);
    i2s_del_channel(txChan_);
    txChan_ = nullptr;
  }
}

bool AudioEngine::setupI2s() {
  teardownI2s();

  i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chanCfg.dma_desc_num = 8;
  chanCfg.dma_frame_num = 512;
  chanCfg.auto_clear = true;

  if (i2s_new_channel(&chanCfg, &txChan_, nullptr) != ESP_OK) {
    txChan_ = nullptr;
    return false;
  }

  i2s_std_config_t stdCfg{};
  stdCfg.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE);
  stdCfg.slot_cfg =
      I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  stdCfg.gpio_cfg.mclk = I2S_GPIO_UNUSED;
  stdCfg.gpio_cfg.bclk = static_cast<gpio_num_t>(I2S_BCLK);
  stdCfg.gpio_cfg.ws = static_cast<gpio_num_t>(I2S_LRC);
  stdCfg.gpio_cfg.dout = static_cast<gpio_num_t>(I2S_DOUT);
  stdCfg.gpio_cfg.din = I2S_GPIO_UNUSED;

  if (i2s_channel_init_std_mode(txChan_, &stdCfg) != ESP_OK ||
      i2s_channel_enable(txChan_) != ESP_OK) {
    teardownI2s();
    return false;
  }

  currentSampleRate_ = AUDIO_SAMPLE_RATE;
  return true;
}

void AudioEngine::syncSampleRate() {
  if (txChan_ == nullptr) return;
  const uint32_t sr = source_.sampleRate();
  if (sr < 8000U || sr > 192000U || sr == currentSampleRate_) {
    return;
  }
  i2s_std_clk_config_t clkCfg = I2S_STD_CLK_DEFAULT_CONFIG(sr);
  i2s_channel_disable(txChan_);
  if (i2s_channel_reconfig_std_clock(txChan_, &clkCfg) == ESP_OK) {
    currentSampleRate_ = sr;
  }
  i2s_channel_enable(txChan_);
}

bool AudioEngine::begin(uint8_t initialVolumePct, uint16_t startIndex,
                        bool startPaused, uint32_t initialSeekMs) {
  if (initialized_) {
    return true;
  }

  trackCount_ = source_.trackCount();
  if (trackCount_ == 0) {
    return false;
  }

  trackIndex_ = (startIndex < trackCount_) ? startIndex : 0;
  status_ = startPaused ? PlaybackStatus::Paused : PlaybackStatus::Playing;
  dsp_.reset(AudioEffect::Space3D);
  testTone_ = false;
  tonePhase_ = 0.0f;
  volumePct_ = (initialVolumePct > 100) ? 100 : initialVolumePct;
  currentGain_ = 0.0f;
  pendingTrackOpen_ = false;
  stateSeq_ = 1;

  if (!source_.openTrack(trackIndex_)) {
    return false;
  }
  // Defer initial seek to audioTask (16 KB stack) so OGG Vorbis inverse_mdct never overflows loopTask!
  pendingInitialSeekMs_ = initialSeekMs;

  cmdQueue_ = xQueueCreate(16, sizeof(PlayerCommand));
  if (cmdQueue_ == nullptr) {
    return false;
  }

  if (!setupI2s()) {
    vQueueDelete(cmdQueue_);
    cmdQueue_ = nullptr;
    return false;
  }
  syncSampleRate();

  publishSnapshot();

  const BaseType_t created = xTaskCreatePinnedToCore(
      taskEntry, "audio_engine", AUDIO_TASK_STACK_BYTES, this,
      AUDIO_TASK_PRIORITY, &taskHandle_, AUDIO_TASK_CORE);
  if (created != pdPASS) {
    teardownI2s();
    vQueueDelete(cmdQueue_);
    cmdQueue_ = nullptr;
    return false;
  }

  initialized_ = true;
  return true;
}

bool AudioEngine::sendCommand(CommandType cmd, uint16_t arg) {
  if (!initialized_ || cmdQueue_ == nullptr) {
    return false;
  }
  const PlayerCommand msg{cmd, arg};
  return xQueueSend(cmdQueue_, &msg, 0) == pdTRUE;
}

PlayerSnapshot AudioEngine::snapshot() const {
  PlayerSnapshot copy{};
  portENTER_CRITICAL(&snapshotMux_);
  copy = snapshot_;
  portEXIT_CRITICAL(&snapshotMux_);
  return copy;
}

void AudioEngine::publishSnapshot() {
  PlayerSnapshot next{};
  next.status = status_;
  next.playMode = playMode_;
  next.effect = dsp_.effect();
  next.testTone = testTone_;
  next.trackIndex = trackIndex_;
  next.trackCount = trackCount_;
  next.volumePct = volumePct_;
  next.sampleRate = currentSampleRate_;
  next.bitrate = source_.bitrate();
  next.positionMs = pendingTrackOpen_ ? 0U : source_.positionMs();
  next.durationMs = source_.durationMs(trackIndex_);
  next.trackTitle = testTone_ ? "440Hz SINE TEST" : source_.trackTitle(trackIndex_);
  for (size_t b = 0; b < VISUALIZER_BARS; ++b) {
    int val = static_cast<int>(barLevels_[b] + 0.5f);
    if (val < 0) val = 0;
    if (val > 100) val = 100;
    next.bars[b] = static_cast<uint8_t>(val);
  }
  next.stateSeq = stateSeq_;

  portENTER_CRITICAL(&snapshotMux_);
  snapshot_ = next;
  portEXIT_CRITICAL(&snapshotMux_);
}

void AudioEngine::applyCommand(const PlayerCommand& cmd) {
  switch (cmd.type) {
    case CommandType::TogglePlayPause:
      status_ = (status_ == PlaybackStatus::Playing) ? PlaybackStatus::Paused
                                                     : PlaybackStatus::Playing;
      ++stateSeq_;
      break;

    case CommandType::Pause:
      if (status_ != PlaybackStatus::Paused) {
        status_ = PlaybackStatus::Paused;
        ++stateSeq_;
      }
      break;

    case CommandType::Resume:
      if (status_ != PlaybackStatus::Playing) {
        status_ = PlaybackStatus::Playing;
        ++stateSeq_;
      }
      break;

    case CommandType::SelectTrack:
      trackCount_ = source_.trackCount();
      if (trackCount_ > 0) {
        trackIndex_ = (cmd.arg < trackCount_) ? cmd.arg : 0;
        status_ = PlaybackStatus::Playing;
        source_.openTrack(trackIndex_);
        syncSampleRate();
        dsp_.reset(dsp_.effect());
        pendingTrackOpen_ = false;
        ++stateSeq_;
      }
      break;

    case CommandType::NextTrack:
      trackIndex_ = static_cast<uint16_t>((trackIndex_ + 1U) % trackCount_);
      if (currentGain_ <= kSilenceEpsilon || status_ == PlaybackStatus::Paused) {
        source_.openTrack(trackIndex_);
        syncSampleRate();
        dsp_.reset(dsp_.effect());
        pendingTrackOpen_ = false;
      } else {
        pendingTrackOpen_ = true;
      }
      ++stateSeq_;
      break;

    case CommandType::PrevTrack:
      trackIndex_ = static_cast<uint16_t>((trackIndex_ + trackCount_ - 1U) % trackCount_);
      if (currentGain_ <= kSilenceEpsilon || status_ == PlaybackStatus::Paused) {
        source_.openTrack(trackIndex_);
        syncSampleRate();
        dsp_.reset(dsp_.effect());
        pendingTrackOpen_ = false;
      } else {
        pendingTrackOpen_ = true;
      }
      ++stateSeq_;
      break;

    case CommandType::RestartTrack:
      if (currentGain_ <= kSilenceEpsilon || status_ == PlaybackStatus::Paused) {
        source_.openTrack(trackIndex_);
        syncSampleRate();
        dsp_.reset(dsp_.effect());
        pendingTrackOpen_ = false;
      } else {
        pendingTrackOpen_ = true;
      }
      ++stateSeq_;
      break;

    case CommandType::SeekForward: {
      const uint32_t stepMs = (cmd.arg > 0 ? static_cast<uint32_t>(cmd.arg) : 5U) * 1000U;
      const uint32_t curMs = source_.positionMs();
      const uint32_t durMs = source_.durationMs(trackIndex_);
      uint32_t targetMs = curMs + stepMs;
      if (durMs > 1000U && targetMs > durMs - 1000U) {
        targetMs = durMs - 1000U;
      }
      // Flush I2S DMA with silence before seeking so DAC never repeats stale audio
      if (txChan_ != nullptr) {
        memset(pcmBuf_, 0, sizeof(pcmBuf_));
        size_t bw = 0;
        i2s_channel_write(txChan_, pcmBuf_, sizeof(pcmBuf_), &bw, pdMS_TO_TICKS(20));
      }
      currentGain_ = 0.0f;
      if (source_.seekToMs(targetMs)) {
        dsp_.reset(dsp_.effect());
        ++stateSeq_;
      }
      break;
    }

    case CommandType::SeekBackward: {
      const uint32_t stepMs = (cmd.arg > 0 ? static_cast<uint32_t>(cmd.arg) : 5U) * 1000U;
      const uint32_t curMs = source_.positionMs();
      const uint32_t targetMs = (curMs > stepMs) ? (curMs - stepMs) : 0U;
      if (txChan_ != nullptr) {
        memset(pcmBuf_, 0, sizeof(pcmBuf_));
        size_t bw = 0;
        i2s_channel_write(txChan_, pcmBuf_, sizeof(pcmBuf_), &bw, pdMS_TO_TICKS(20));
      }
      currentGain_ = 0.0f;
      if (source_.seekToMs(targetMs)) {
        dsp_.reset(dsp_.effect());
        ++stateSeq_;
      }
      break;
    }

    case CommandType::SeekToSec: {
      const uint32_t durMs = source_.durationMs(trackIndex_);
      uint32_t targetMs = static_cast<uint32_t>(cmd.arg) * 1000U;
      if (durMs > 1000U && targetMs > durMs - 1000U) {
        targetMs = durMs - 1000U;
      }
      if (txChan_ != nullptr) {
        memset(pcmBuf_, 0, sizeof(pcmBuf_));
        size_t bw = 0;
        i2s_channel_write(txChan_, pcmBuf_, sizeof(pcmBuf_), &bw, pdMS_TO_TICKS(20));
      }
      currentGain_ = 0.0f;
      if (source_.seekToMs(targetMs)) {
        dsp_.reset(dsp_.effect());
        ++stateSeq_;
      }
      break;
    }

    case CommandType::VolumeUp: {
      const uint16_t nextVol = static_cast<uint16_t>(volumePct_) + AUDIO_VOLUME_STEP;
      volumePct_ = (nextVol > 100U) ? 100U : static_cast<uint8_t>(nextVol);
      ++stateSeq_;
      break;
    }

    case CommandType::VolumeDown:
      volumePct_ = (volumePct_ > AUDIO_VOLUME_STEP)
                       ? static_cast<uint8_t>(volumePct_ - AUDIO_VOLUME_STEP)
                       : 0U;
      ++stateSeq_;
      break;

    case CommandType::SetVolume:
      volumePct_ = (cmd.arg > 100U) ? 100U : static_cast<uint8_t>(cmd.arg);
      ++stateSeq_;
      break;

    case CommandType::ToggleEffect:
      dsp_.setEffect(nextAudioEffect(dsp_.effect()));
      ++stateSeq_;
      break;

    case CommandType::PrevEffect:
      dsp_.setEffect(prevAudioEffect(dsp_.effect()));
      ++stateSeq_;
      break;

    case CommandType::SetEffect:
      if (cmd.arg < static_cast<uint16_t>(AudioEffect::Count)) {
        dsp_.setEffect(static_cast<AudioEffect>(cmd.arg));
        ++stateSeq_;
      }
      break;

    case CommandType::CyclePlayMode:
      playMode_ = static_cast<PlayMode>((static_cast<uint8_t>(playMode_) + 1U) % 3U);
      ++stateSeq_;
      break;

    case CommandType::SetPlayMode:
      if (cmd.arg < 3U) {
        playMode_ = static_cast<PlayMode>(cmd.arg);
        ++stateSeq_;
      }
      break;

    case CommandType::ToggleTestTone:
      testTone_ = !testTone_;
      tonePhase_ = 0.0f;
      ++stateSeq_;
      break;
  }
}

void AudioEngine::drainCommands() {
  PlayerCommand cmd{};
  while (xQueueReceive(cmdQueue_, &cmd, 0) == pdTRUE) {
    applyCommand(cmd);
  }
}

void AudioEngine::generateTestTone(int16_t* stereoOut, size_t frames) {
  constexpr float kPhaseInc = kTwoPi * 440.0f / static_cast<float>(AUDIO_SAMPLE_RATE);
  for (size_t i = 0; i < frames; ++i) {
    const int16_t sample = static_cast<int16_t>(sinf(tonePhase_) * 24000.0f);
    stereoOut[i * 2] = sample;
    stereoOut[i * 2 + 1] = sample;
    tonePhase_ += kPhaseInc;
    if (tonePhase_ >= kTwoPi) {
      tonePhase_ -= kTwoPi;
    }
  }
}

void AudioEngine::updateVisualizer(const int16_t* /*stereoPcm*/, size_t /*frames*/, bool /*active*/) {
  // Spectrum visualizer disabled in favor of synced LRC lyrics display
}

void AudioEngine::taskEntry(void* arg) {
  static_cast<AudioEngine*>(arg)->audioTaskLoop();
}

void AudioEngine::audioTaskLoop() {
  if (pendingInitialSeekMs_ > 0) {
    source_.seekToMs(pendingInitialSeekMs_);
    pendingInitialSeekMs_ = 0;
    publishSnapshot();
  }
  for (;;) {
    drainCommands();

    const bool wantAudio = (status_ == PlaybackStatus::Playing) && !pendingTrackOpen_;
    const float targetGain = wantAudio ? volumeToGain(volumePct_) : 0.0f;
    const bool needSource = wantAudio || (currentGain_ > kSilenceEpsilon);

    if (!needSource) {
      memset(pcmBuf_, 0, sizeof(pcmBuf_));
      updateVisualizer(pcmBuf_, AUDIO_FRAMES_PER_CHUNK, false);
    } else {
      if (testTone_) {
        generateTestTone(pcmBuf_, AUDIO_FRAMES_PER_CHUNK);
      } else {
        size_t produced = 0;
        while (produced < AUDIO_FRAMES_PER_CHUNK) {
          const size_t n =
              source_.readFrames(pcmBuf_ + produced * 2, AUDIO_FRAMES_PER_CHUNK - produced);
          if (n > 0) {
            produced += n;
          } else if (pendingTrackOpen_) {
            memset(pcmBuf_ + produced * 2, 0,
                   (AUDIO_FRAMES_PER_CHUNK - produced) * 2 * sizeof(int16_t));
            break;
          } else {
            if (trackCount_ > 0) {
              if (playMode_ == PlayMode::SingleLoop) {
                // Keep same trackIndex_
              } else if (playMode_ == PlayMode::Shuffle && trackCount_ > 1) {
                uint16_t nextIdx = static_cast<uint16_t>(esp_random() % trackCount_);
                if (nextIdx == trackIndex_) {
                  nextIdx = static_cast<uint16_t>((trackIndex_ + 1U) % trackCount_);
                }
                trackIndex_ = nextIdx;
              } else {
                trackIndex_ = static_cast<uint16_t>((trackIndex_ + 1U) % trackCount_);
              }
            }
            source_.openTrack(trackIndex_);
            syncSampleRate();
            ++stateSeq_;
            if (source_.readFrames(pcmBuf_ + produced * 2, 1) == 0) {
              memset(pcmBuf_ + produced * 2, 0,
                     (AUDIO_FRAMES_PER_CHUNK - produced) * 2 * sizeof(int16_t));
              break;
            }
            produced += 1;
          }
        }
      }

      updateVisualizer(pcmBuf_, AUDIO_FRAMES_PER_CHUNK, wantAudio);

      constexpr float kInv32768 = 1.0f / 32768.0f;
      for (size_t i = 0; i < AUDIO_FRAMES_PER_CHUNK; ++i) {
        if (currentGain_ < targetGain) {
          currentGain_ += kGainRampStep;
          if (currentGain_ > targetGain) currentGain_ = targetGain;
        } else if (currentGain_ > targetGain) {
          currentGain_ -= kGainRampStep;
          if (currentGain_ < targetGain) currentGain_ = targetGain;
        }

        const float inL = static_cast<float>(pcmBuf_[i * 2]) * kInv32768;
        const float inR = static_cast<float>(pcmBuf_[i * 2 + 1]) * kInv32768;
        float outL = 0.0f;
        float outR = 0.0f;
        dsp_.processFrame(inL, inR, currentGain_, outL, outR);

        int32_t sL = static_cast<int32_t>(lroundf(outL * 32767.0f));
        int32_t sR = static_cast<int32_t>(lroundf(outR * 32767.0f));
        if (sL > 32767) sL = 32767;
        if (sL < -32768) sL = -32768;
        if (sR > 32767) sR = 32767;
        if (sR < -32768) sR = -32768;
        pcmBuf_[i * 2] = static_cast<int16_t>(sL);
        pcmBuf_[i * 2 + 1] = static_cast<int16_t>(sR);
      }

      if (pendingTrackOpen_ && currentGain_ <= kSilenceEpsilon) {
        currentGain_ = 0.0f;
        source_.openTrack(trackIndex_);
        syncSampleRate();
        dsp_.reset(dsp_.effect());
        pendingTrackOpen_ = false;
      }
    }

    publishSnapshot();

    size_t bytesWritten = 0;
    if (txChan_ != nullptr) {
      const size_t bytesToWrite = AUDIO_FRAMES_PER_CHUNK * 2 * sizeof(int16_t);
      i2s_channel_write(txChan_, pcmBuf_, bytesToWrite, &bytesWritten, pdMS_TO_TICKS(100));
    }
    if (bytesWritten == 0) {
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }
}
