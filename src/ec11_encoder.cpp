#include "ec11_encoder.h"

#include <Arduino.h>

namespace {

constexpr int kPcntLowLimit = -30000;
constexpr int kPcntHighLimit = 30000;
constexpr int kPcntResetThreshold = 20000;
// 10us hardware glitch filter (within ESP32-S3 80MHz APB 1023-cycle ~12.7us max)
constexpr uint32_t kPcntGlitchFilterNs = 10000U;

}  // namespace

Ec11Encoder::Ec11Encoder(int pinS1, int pinS2, int pinKey, bool invertDir,
                         int pulsesPerDetent, uint32_t debounceMs,
                         uint32_t longPressMs)
    : pinS1_(pinS1),
      pinS2_(pinS2),
      pinKey_(pinKey),
      invertDir_(invertDir),
      pulsesPerDetent_(pulsesPerDetent > 0 ? pulsesPerDetent : 4),
      debounceMs_(debounceMs),
      longPressMs_(longPressMs) {}

bool Ec11Encoder::begin() {
  pinMode(pinS1_, INPUT_PULLUP);
  pinMode(pinS2_, INPUT_PULLUP);
  pinMode(pinKey_, INPUT_PULLUP);

  const bool initialKey = (digitalRead(pinKey_) == HIGH);
  lastRawKey_ = initialKey;
  stableKey_ = initialKey;
  lastBounceMs_ = millis();
  pressStartMs_ = lastBounceMs_;
  longPressFired_ = false;
  usedAsPushTurn_ = false;

  pcnt_unit_config_t unitCfg = {};
  unitCfg.low_limit = kPcntLowLimit;
  unitCfg.high_limit = kPcntHighLimit;
  if (pcnt_new_unit(&unitCfg, &unit_) != ESP_OK) {
    return false;
  }

  pcnt_glitch_filter_config_t filterCfg = {};
  filterCfg.max_glitch_ns = kPcntGlitchFilterNs;
  if (pcnt_unit_set_glitch_filter(unit_, &filterCfg) != ESP_OK) {
    return false;
  }

  // Full x4 quadrature decoding across S1 (A/CLK) and S2 (B/DT)
  pcnt_chan_config_t chanACfg = {};
  chanACfg.edge_gpio_num = pinS1_;
  chanACfg.level_gpio_num = pinS2_;
  if (pcnt_new_channel(unit_, &chanACfg, &chanA_) != ESP_OK) {
    return false;
  }

  pcnt_chan_config_t chanBCfg = {};
  chanBCfg.edge_gpio_num = pinS2_;
  chanBCfg.level_gpio_num = pinS1_;
  if (pcnt_new_channel(unit_, &chanBCfg, &chanB_) != ESP_OK) {
    return false;
  }

  if (pcnt_channel_set_edge_action(chanA_, PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                   PCNT_CHANNEL_EDGE_ACTION_INCREASE) != ESP_OK ||
      pcnt_channel_set_level_action(chanA_, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                    PCNT_CHANNEL_LEVEL_ACTION_INVERSE) != ESP_OK) {
    return false;
  }

  if (pcnt_channel_set_edge_action(chanB_, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                   PCNT_CHANNEL_EDGE_ACTION_DECREASE) != ESP_OK ||
      pcnt_channel_set_level_action(chanB_, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                    PCNT_CHANNEL_LEVEL_ACTION_INVERSE) != ESP_OK) {
    return false;
  }

  if (pcnt_unit_enable(unit_) != ESP_OK ||
      pcnt_unit_clear_count(unit_) != ESP_OK ||
      pcnt_unit_start(unit_) != ESP_OK) {
    return false;
  }

  lastRawCount_ = 0;
  rawAccum_ = 0;
  pcntReady_ = true;
  return true;
}

Ec11PollResult Ec11Encoder::poll(uint32_t nowMs) {
  Ec11PollResult result{0, 0, Ec11ButtonEvent::None};

  // 1. Push switch (Active LOW): 20ms debounce + short (<600ms) / long (>=600ms)
  const bool rawKey = (digitalRead(pinKey_) == HIGH);
  if (rawKey != lastRawKey_) {
    lastRawKey_ = rawKey;
    lastBounceMs_ = nowMs;
  }

  if ((nowMs - lastBounceMs_) >= debounceMs_ && rawKey != stableKey_) {
    stableKey_ = rawKey;
    if (!stableKey_) {
      // Pressed (LOW)
      pressStartMs_ = nowMs;
      longPressFired_ = false;
      usedAsPushTurn_ = false;
    } else {
      // Released (HIGH)
      if (!longPressFired_ && !usedAsPushTurn_) {
        result.button = Ec11ButtonEvent::ShortPress;
      }
      usedAsPushTurn_ = false;
    }
  }

  // 2. Hardware PCNT quadrature detent calibration (1 step per physical detent)
  if (pcntReady_) {
    int raw = 0;
    if (pcnt_unit_get_count(unit_, &raw) == ESP_OK) {
      const int delta = raw - lastRawCount_;
      lastRawCount_ = raw;
      rawAccum_ += delta;

      if (raw >= kPcntResetThreshold || raw <= -kPcntResetThreshold) {
        if (pcnt_unit_clear_count(unit_) == ESP_OK) {
          lastRawCount_ = 0;
        }
      }

      const int32_t detents = rawAccum_ / pulsesPerDetent_;
      if (detents != 0) {
        rawAccum_ -= detents * pulsesPerDetent_;
        const int32_t signedStep = invertDir_ ? -detents : detents;
        if (!stableKey_) {
          // Button is held while rotating -> Push & Turn (suppresses Short/Long press)
          result.pushTurnDelta = signedStep;
          usedAsPushTurn_ = true;
        } else {
          result.detentDelta = signedStep;
        }
      }
    }
  }

  if (!stableKey_ && !usedAsPushTurn_) {
    const uint32_t repeatIntervalMs = longPressMs_ + 100UL;  // 600ms steady repeat (100ms faster than 700ms)
    if (!longPressFired_ && (nowMs - pressStartMs_) >= longPressMs_) {
      longPressFired_ = true;
      lastLongRepeatMs_ = nowMs;
      result.button = Ec11ButtonEvent::LongPress;
    } else if (longPressFired_ && (nowMs - lastLongRepeatMs_) >= repeatIntervalMs) {
      lastLongRepeatMs_ = nowMs;
      result.button = Ec11ButtonEvent::LongPressRepeat;
    }
  }

  return result;
}
