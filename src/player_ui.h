#pragma once

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <stdint.h>

#include "config.h"
#include "player_state.h"

class PlayerUI {
 public:
  PlayerUI();

  void begin();
  void render(const PlayerSnapshot& snap);

 private:
  void drawStaticChrome();
  void drawStatus(PlaybackStatus status);
  void drawVolume(uint8_t volumePct);
  void drawTrackInfo(uint8_t trackIndex, uint8_t trackCount, AudioEffect effect,
                     const char* title);
  void drawVisualizer(const uint8_t bars[VISUALIZER_BARS]);
  void drawBarSlice(int16_t x, uint16_t fromH, uint16_t toH);
  void drawProgress(uint32_t positionMs, uint32_t durationMs);
  void drawTimeRow(uint32_t positionMs, uint32_t durationMs);
  static void formatTime(uint32_t totalSeconds, char out[6]);

  Adafruit_ST7789 tft_;
  bool hasRendered_ = false;
  PlaybackStatus lastStatus_ = PlaybackStatus::Paused;
  uint8_t lastVolumePct_ = 255;
  uint8_t lastTrackIndex_ = 255;
  uint8_t lastTrackCount_ = 0;
  AudioEffect lastEffect_ = AudioEffect::Original;
  const char* lastTrackTitle_ = nullptr;
  uint16_t lastBarHeights_[VISUALIZER_BARS]{};
  uint16_t lastProgFillW_ = 0;
  uint32_t lastPosSec_ = UINT32_MAX;
  uint32_t lastDurSec_ = UINT32_MAX;
};
