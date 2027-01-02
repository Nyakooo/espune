#pragma once

#include <stdint.h>
#include "config.h"
#include "space3d_dsp.h"

enum class PlaybackStatus : uint8_t {
  Playing,
  Paused,
};

enum class PlayMode : uint8_t {
  ListLoop = 0,
  SingleLoop,
  Shuffle,
};

inline const char* playModeLabel(PlayMode mode) {
  switch (mode) {
    case PlayMode::ListLoop:   return "列表循环";
    case PlayMode::SingleLoop: return "单曲循环";
    case PlayMode::Shuffle:    return "随机播放";
    default:                   return "列表循环";
  }
}

enum class CommandType : uint8_t {
  TogglePlayPause,
  Pause,
  Resume,
  NextTrack,
  PrevTrack,
  RestartTrack,
  SelectTrack,
  SeekForward,
  SeekBackward,
  SeekToSec,
  VolumeUp,
  VolumeDown,
  SetVolume,
  ToggleEffect,
  PrevEffect,
  SetEffect,
  CyclePlayMode,
  SetPlayMode,
  ToggleTestTone,
};

struct PlayerCommand {
  CommandType type;
  uint16_t arg;
};

struct PlayerSnapshot {
  PlaybackStatus status;
  PlayMode playMode;
  AudioEffect effect;
  bool testTone;
  uint16_t trackIndex;
  uint16_t trackCount;
  uint8_t volumePct;
  uint32_t sampleRate;
  uint32_t bitrate;
  uint32_t positionMs;
  uint32_t durationMs;
  const char* trackTitle;
  uint8_t bars[VISUALIZER_BARS];
  uint32_t stateSeq;
};
