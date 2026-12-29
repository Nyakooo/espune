#pragma once

#include <stdint.h>
#include "config.h"
#include "space3d_dsp.h"

enum class PlaybackStatus : uint8_t {
  Playing,
  Paused,
};

enum class CommandType : uint8_t {
  TogglePlayPause,
  NextTrack,
  PrevTrack,
  RestartTrack,
  VolumeUp,
  VolumeDown,
  ToggleEffect,
  ToggleTestTone,
};

struct PlayerCommand {
  CommandType type;
};

struct PlayerSnapshot {
  PlaybackStatus status;
  AudioEffect effect;
  bool testTone;
  uint8_t trackIndex;
  uint8_t trackCount;
  uint8_t volumePct;
  uint32_t positionMs;
  uint32_t durationMs;
  const char* trackTitle;
  uint8_t bars[VISUALIZER_BARS];
  uint32_t stateSeq;
};
