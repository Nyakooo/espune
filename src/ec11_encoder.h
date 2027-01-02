#pragma once

#include <stdint.h>
#include <driver/pulse_cnt.h>

enum class Ec11ButtonEvent : uint8_t {
  None = 0,
  ShortPress,
  LongPress,
  LongPressRepeat,
};

struct Ec11PollResult {
  int32_t detentDelta;        // Normal rotation (+CW / -CCW)
  int32_t pushTurnDelta;      // Push & Turn rotation (held + rotated)
  Ec11ButtonEvent button;     // ShortPress or LongPress
};

class Ec11Encoder {
 public:
  Ec11Encoder(int pinS1, int pinS2, int pinKey, bool invertDir = false,
              int pulsesPerDetent = 4, uint32_t debounceMs = 20UL,
              uint32_t longPressMs = 600UL);

  bool begin();
  Ec11PollResult poll(uint32_t nowMs);

 private:
  int pinS1_;
  int pinS2_;
  int pinKey_;
  bool invertDir_;
  int pulsesPerDetent_;
  uint32_t debounceMs_;
  uint32_t longPressMs_;

  pcnt_unit_handle_t unit_ = nullptr;
  pcnt_channel_handle_t chanA_ = nullptr;
  pcnt_channel_handle_t chanB_ = nullptr;
  bool pcntReady_ = false;

  int lastRawCount_ = 0;
  int32_t rawAccum_ = 0;

  // Active-LOW button debounce & short/long press state
  bool lastRawKey_ = true;
  bool stableKey_ = true;
  uint32_t lastBounceMs_ = 0;
  uint32_t pressStartMs_ = 0;
  uint32_t lastLongRepeatMs_ = 0;
  bool longPressFired_ = false;
  bool usedAsPushTurn_ = false;
};
