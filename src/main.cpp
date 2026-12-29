#include <Arduino.h>

#include "audio_engine.h"
#include "audio_mp3.h"
#include "config.h"
#include "player_state.h"
#include "player_ui.h"

namespace {

constexpr Mp3TrackSpec kPlaylist[] = {
    {"/we_dont_talk.mp3", "We Don't Talk Anymore"},
    {"/lights.mp3", "MetroGnome - Lights"},
};
constexpr uint8_t kPlaylistCount = sizeof(kPlaylist) / sizeof(kPlaylist[0]);
constexpr uint32_t kDoubleClickWindowMs = 350UL;

Mp3FileAudioSource mp3Source(kPlaylist, kPlaylistCount);
AudioEngine audioEngine(mp3Source);
PlayerUI playerUI;

// BOOT button state (active LOW): short = play/pause, double = next track, long = toggle 3D
bool lastRawBtn = true;
bool stableBtn = true;
uint32_t lastBounceMs = 0;
uint32_t pressStartMs = 0;
bool longPressFired = false;
bool pendingSingleClick = false;
uint32_t lastReleaseMs = 0;

uint32_t lastUiRenderMs = 0;
uint32_t lastRenderedSeq = 0;

const char* statusName(PlaybackStatus status) {
  return (status == PlaybackStatus::Playing) ? "PLAYING" : "PAUSED";
}

const char* effectName(AudioEffect effect) {
  return (effect == AudioEffect::Space3D) ? "3D SPACE" : "ORIGINAL";
}

void printStatus(const char* prefix, const PlayerSnapshot& snap) {
  const uint32_t posSec = snap.positionMs / 1000U;
  const uint32_t durSec = snap.durationMs / 1000U;
  Serial.printf(
      "%s %s | %02u/%02u | FX: %s | \"%s\" | VOL %u%% | %02lu:%02lu/%02lu:%02lu\n",
      prefix, statusName(snap.status), static_cast<unsigned>(snap.trackIndex + 1U),
      static_cast<unsigned>(snap.trackCount), effectName(snap.effect),
      (snap.trackTitle != nullptr) ? snap.trackTitle : "UNKNOWN",
      static_cast<unsigned>(snap.volumePct),
      static_cast<unsigned long>(posSec / 60U), static_cast<unsigned long>(posSec % 60U),
      static_cast<unsigned long>(durSec / 60U), static_cast<unsigned long>(durSec % 60U));
}

void printHelp() {
  Serial.println("Serial commands:");
  Serial.println("  p / <space> : Play / Pause");
  Serial.println("  n / b       : Next / Previous track");
  Serial.println("  r           : Restart current track");
  Serial.println("  e           : Toggle FX (3D SPACE <-> ORIGINAL)");
  Serial.println("  + / -       : Volume +/- 5%");
  Serial.println("  t           : Toggle 440Hz sine test tone");
  Serial.println("  h           : Help & current status");
  Serial.println("BOOT button (GPIO 0): short = Play/Pause, double = Next, long (800ms) = 3D FX");
}

void dispatchCommand(const char* sourceTag, CommandType cmd) {
  const uint32_t prevSeq = audioEngine.snapshot().stateSeq;
  if (!audioEngine.sendCommand(cmd)) {
    Serial.printf("[%s] Command queue busy\n", sourceTag);
    return;
  }

  const uint32_t startMs = millis();
  PlayerSnapshot snap = audioEngine.snapshot();
  while (snap.stateSeq == prevSeq && (millis() - startMs) < 50UL) {
    delay(2);
    snap = audioEngine.snapshot();
  }

  printStatus(sourceTag, snap);
}

void pollSerial() {
  while (Serial.available() > 0) {
    const int ch = Serial.read();
    if (ch == '\r' || ch == '\n') {
      continue;
    }

    switch (ch) {
      case 'p':
      case 'P':
      case ' ':
        dispatchCommand("[CMD:PLAY/PAUSE]", CommandType::TogglePlayPause);
        break;
      case 'n':
      case 'N':
        dispatchCommand("[CMD:NEXT]", CommandType::NextTrack);
        break;
      case 'b':
      case 'B':
        dispatchCommand("[CMD:PREV]", CommandType::PrevTrack);
        break;
      case 'r':
      case 'R':
        dispatchCommand("[CMD:RESTART]", CommandType::RestartTrack);
        break;
      case 'e':
      case 'E':
        dispatchCommand("[CMD:FX]", CommandType::ToggleEffect);
        break;
      case '+':
      case '=':
        dispatchCommand("[CMD:VOL+]", CommandType::VolumeUp);
        break;
      case '-':
      case '_':
        dispatchCommand("[CMD:VOL-]", CommandType::VolumeDown);
        break;
      case 't':
      case 'T':
        dispatchCommand("[CMD:TONE]", CommandType::ToggleTestTone);
        break;
      case 'h':
      case 'H':
      case '?':
        printHelp();
        printStatus("[STATUS]", audioEngine.snapshot());
        break;
      default:
        Serial.printf("[CMD] Unknown key '%c' (press 'h' for help)\n", static_cast<char>(ch));
        break;
    }
  }
}

void pollBootButton(uint32_t nowMs) {
  const bool raw = (digitalRead(BOOT_BTN_PIN) == HIGH);
  if (raw != lastRawBtn) {
    lastRawBtn = raw;
    lastBounceMs = nowMs;
  }

  if ((nowMs - lastBounceMs) >= BOOT_DEBOUNCE_MS && raw != stableBtn) {
    stableBtn = raw;
    if (!stableBtn) {
      pressStartMs = nowMs;
      longPressFired = false;
    } else if (!longPressFired) {
      if (pendingSingleClick && (nowMs - lastReleaseMs) <= kDoubleClickWindowMs) {
        pendingSingleClick = false;
        dispatchCommand("[BTN:DOUBLE]", CommandType::NextTrack);
      } else {
        pendingSingleClick = true;
        lastReleaseMs = nowMs;
      }
    }
  }

  if (!stableBtn && !longPressFired && (nowMs - pressStartMs) >= BOOT_LONG_PRESS_MS) {
    longPressFired = true;
    pendingSingleClick = false;
    dispatchCommand("[BTN:LONG_FX]", CommandType::ToggleEffect);
  }

  if (pendingSingleClick && stableBtn && (nowMs - lastReleaseMs) > kDoubleClickWindowMs) {
    pendingSingleClick = false;
    dispatchCommand("[BTN:SHORT]", CommandType::TogglePlayPause);
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(200);

  Serial.println();
  Serial.println("=== Espune: ESP32-S3 ST7789 + I2S MP3 Player ===");

  pinMode(BOOT_BTN_PIN, INPUT_PULLUP);

  playerUI.begin();
  Serial.printf("[INIT] ST7789 OK (%dx%d, SPI mode=%d, freq=%lu Hz, rot=%d, invert=%d)\n",
                TFT_WIDTH, TFT_HEIGHT, TFT_SPI_MODE,
                static_cast<unsigned long>(TFT_SPI_FREQ), TFT_ROTATION,
                TFT_INVERT ? 1 : 0);

  if (mp3Source.begin()) {
    Serial.printf("[INIT] MP3 OK (%u tracks loaded, active: %lu Hz, %lu kbps)\n",
                  static_cast<unsigned>(mp3Source.trackCount()),
                  static_cast<unsigned long>(mp3Source.sampleRate()),
                  static_cast<unsigned long>(mp3Source.bitrate() / 1000UL));
  } else {
    Serial.println("[INIT] MP3 FAILED! Run 'pio run -t uploadfs' to flash MP3 files.");
  }

  if (audioEngine.begin(AUDIO_DEFAULT_VOLUME)) {
    Serial.printf("[INIT] I2S OK (BCLK=%d, LRC=%d, DOUT=%d, %lu Hz 16-bit stereo)\n",
                  I2S_BCLK, I2S_LRC, I2S_DOUT,
                  static_cast<unsigned long>(AUDIO_SAMPLE_RATE));
  } else {
    Serial.println("[INIT] I2S FAILED! Check MP3 source and I2S config.");
  }

  const PlayerSnapshot initial = audioEngine.snapshot();
  playerUI.render(initial);
  lastUiRenderMs = millis();
  lastRenderedSeq = initial.stateSeq;

  printStatus("[READY]", initial);
  printHelp();
}

void loop() {
  const uint32_t nowMs = millis();
  pollSerial();
  pollBootButton(nowMs);

  const PlayerSnapshot snap = audioEngine.snapshot();
  if ((nowMs - lastUiRenderMs) >= UI_REFRESH_MS || snap.stateSeq != lastRenderedSeq) {
    playerUI.render(snap);
    lastUiRenderMs = nowMs;
    lastRenderedSeq = snap.stateSeq;
  }

  delay(5);
}
