#pragma once

#include <Arduino.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "audio_source.h"
#include "config.h"
#include "player_state.h"
#include "space3d_dsp.h"

class AudioEngine {
 public:
  explicit AudioEngine(AudioSource& source);
  ~AudioEngine();

  bool begin(uint8_t initialVolumePct = AUDIO_DEFAULT_VOLUME, uint16_t startIndex = 0,
             bool startPaused = false, uint32_t initialSeekMs = 0);
  bool sendCommand(CommandType cmd, uint16_t arg = 0);
  PlayerSnapshot snapshot() const;
  bool isInitialized() const { return initialized_; }

 private:
  static void taskEntry(void* arg);
  void audioTaskLoop();
  void drainCommands();
  void applyCommand(const PlayerCommand& cmd);
  void teardownI2s();
  bool setupI2s();
  void syncSampleRate();
  void generateTestTone(int16_t* stereoOut, size_t frames);
  void updateVisualizer(const int16_t* stereoPcm, size_t frames, bool active);
  void publishSnapshot();
  static float volumeToGain(uint8_t volumePct);

  AudioSource& source_;
  i2s_chan_handle_t txChan_ = nullptr;
  QueueHandle_t cmdQueue_ = nullptr;
  TaskHandle_t taskHandle_ = nullptr;
  mutable portMUX_TYPE snapshotMux_ = portMUX_INITIALIZER_UNLOCKED;
  PlayerSnapshot snapshot_{};
  bool initialized_ = false;

  // Audio task owned state (Core 1 only)
  PlaybackStatus status_ = PlaybackStatus::Playing;
  PlayMode playMode_ = PlayMode::ListLoop;
  Space3DProcessor dsp_;
  bool testTone_ = false;
  float tonePhase_ = 0.0f;
  uint16_t trackIndex_ = 0;
  uint16_t trackCount_ = 0;
  uint8_t volumePct_ = AUDIO_DEFAULT_VOLUME;
  uint32_t currentSampleRate_ = AUDIO_SAMPLE_RATE;
  uint32_t stateSeq_ = 0;
  float currentGain_ = 0.0f;
  bool pendingTrackOpen_ = false;
  uint32_t pendingInitialSeekMs_ = 0;
  float barLevels_[VISUALIZER_BARS]{};
  float goertzelCoeffs_[VISUALIZER_BARS]{};
  int16_t pcmBuf_[AUDIO_FRAMES_PER_CHUNK * 2]{};
};
