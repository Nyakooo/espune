#include "player_ui.h"

#include <SPI.h>
#include <stdio.h>
#include <string.h>

namespace {

// Dark high-contrast RGB565 palette
constexpr uint16_t kColorBg = 0x0842;          // #080C14 deep slate
constexpr uint16_t kColorHeaderBg = 0x10A4;    // #101522 header surface
constexpr uint16_t kColorDivider = 0x2968;     // #2A2E42 hairline divider
constexpr uint16_t kColorTextPrimary = 0xFFFF; // white
constexpr uint16_t kColorTextMuted = 0x9CF3;   // #9C9E9C light slate
constexpr uint16_t kColorPlaying = 0x2F4C;     // #2EE864 emerald green
constexpr uint16_t kColorPaused = 0xFDA0;      // #FFB400 warm amber
constexpr uint16_t kColorCyan = 0x26BF;        // #20D4FF cyan accent
constexpr uint16_t kColorBarLow = 0x1D9F;      // #18B2FF bright blue-cyan
constexpr uint16_t kColorBarMid = 0x2EEB;      // #28DC58 vibrant green
constexpr uint16_t kColorBarHigh = 0xFB44;     // #F86820 warm coral
constexpr uint16_t kColorProgBg = 0x18E5;      // #181C2A empty progress track

// Layout geometry (240x320)
constexpr int16_t kHeaderH = 42;
constexpr int16_t kVisTop = 136;
constexpr int16_t kVisBottom = 246;
constexpr uint16_t kVisHeight = kVisBottom - kVisTop;  // 110 px
constexpr int16_t kBarWidth = 18;
constexpr int16_t kBarGap = 8;
constexpr int16_t kBarPitch = kBarWidth + kBarGap;
constexpr int16_t kVisTotalW = VISUALIZER_BARS * kBarWidth + (VISUALIZER_BARS - 1) * kBarGap;
constexpr int16_t kVisLeft = (TFT_WIDTH - kVisTotalW) / 2;

constexpr uint16_t kBarMidThresh = (kVisHeight * 55U) / 100U;
constexpr uint16_t kBarHighThresh = (kVisHeight * 82U) / 100U;

constexpr int16_t kProgX = 16;
constexpr int16_t kProgY = 264;
constexpr int16_t kProgW = TFT_WIDTH - 32;  // 208 px
constexpr int16_t kProgH = 16;
constexpr int16_t kProgInnerX = kProgX + 2;
constexpr int16_t kProgInnerY = kProgY + 2;
constexpr uint16_t kProgInnerW = kProgW - 4;  // 204 px
constexpr int16_t kProgInnerH = kProgH - 4;   // 12 px

constexpr int16_t kTimeY = 288;

}  // namespace

PlayerUI::PlayerUI() : tft_(&SPI, TFT_CS, TFT_DC, TFT_RST) {}

void PlayerUI::begin() {
  pinMode(TFT_BLK, OUTPUT);
  digitalWrite(TFT_BLK, HIGH);
  delay(50);

  // Must precede tft_.init() so ESP32-S3 does not assign GPIO 13 (TFT_DC) as MISO.
  SPI.begin(TFT_SCLK, -1, TFT_MOSI, -1);
  tft_.init(TFT_WIDTH, TFT_HEIGHT, TFT_SPI_MODE);
  tft_.setSPISpeed(TFT_SPI_FREQ);
  tft_.setRotation(TFT_ROTATION);
  tft_.invertDisplay(TFT_INVERT);
  tft_.setTextWrap(false);

  hasRendered_ = false;
  lastVolumePct_ = 255;
  lastTrackIndex_ = 255;
  lastTrackCount_ = 0;
  lastEffect_ = AudioEffect::Original;
  lastTrackTitle_ = nullptr;
  lastProgFillW_ = 0;
  lastPosSec_ = UINT32_MAX;
  lastDurSec_ = UINT32_MAX;
  memset(lastBarHeights_, 0, sizeof(lastBarHeights_));

  drawStaticChrome();
}

void PlayerUI::drawStaticChrome() {
  tft_.fillScreen(kColorBg);
  tft_.fillRect(0, 0, TFT_WIDTH, kHeaderH, kColorHeaderBg);
  tft_.drawFastHLine(0, kHeaderH, TFT_WIDTH, kColorDivider);
  tft_.drawFastHLine(kVisLeft - 4, kVisBottom + 1, kVisTotalW + 8, kColorDivider);
  tft_.drawRect(kProgX, kProgY, kProgW, kProgH, kColorDivider);
  tft_.fillRect(kProgInnerX, kProgInnerY, kProgInnerW, kProgInnerH, kColorProgBg);
}

void PlayerUI::drawStatus(PlaybackStatus status) {
  tft_.fillRect(8, 8, 118, 26, kColorHeaderBg);

  if (status == PlaybackStatus::Playing) {
    tft_.fillTriangle(12, 14, 12, 28, 24, 21, kColorPlaying);
    tft_.setTextColor(kColorPlaying, kColorHeaderBg);
    tft_.setTextSize(2);
    tft_.setCursor(32, 14);
    tft_.print("PLAYING");
  } else {
    tft_.fillRect(12, 14, 4, 14, kColorPaused);
    tft_.fillRect(19, 14, 4, 14, kColorPaused);
    tft_.setTextColor(kColorPaused, kColorHeaderBg);
    tft_.setTextSize(2);
    tft_.setCursor(32, 14);
    tft_.print("PAUSED");
  }
}

void PlayerUI::drawVolume(uint8_t volumePct) {
  char buf[12];
  snprintf(buf, sizeof(buf), "VOL %u%%", static_cast<unsigned>(volumePct));
  const int16_t textW = static_cast<int16_t>(strlen(buf)) * 12;

  tft_.fillRect(130, 8, TFT_WIDTH - 134, 26, kColorHeaderBg);
  tft_.setTextColor(kColorTextPrimary, kColorHeaderBg);
  tft_.setTextSize(2);
  tft_.setCursor(TFT_WIDTH - 10 - textW, 14);
  tft_.print(buf);
}

void PlayerUI::drawTrackInfo(uint8_t trackIndex, uint8_t trackCount, AudioEffect effect,
                             const char* title) {
  tft_.fillRect(0, 48, TFT_WIDTH, 82, kColorBg);

  const bool is3d = (effect == AudioEffect::Space3D);
  char sub[28];
  snprintf(sub, sizeof(sub), "%02u/%02u %s", static_cast<unsigned>(trackIndex + 1U),
           static_cast<unsigned>(trackCount), is3d ? "3D SPACE" : "ORIGINAL");
  const int16_t subW = static_cast<int16_t>(strlen(sub)) * 12;
  tft_.setTextSize(2);
  tft_.setTextColor(is3d ? kColorCyan : kColorTextMuted, kColorBg);
  tft_.setCursor((TFT_WIDTH - subW) / 2, 54);
  tft_.print(sub);

  const char* safeTitle = (title != nullptr) ? title : "UNKNOWN";
  const size_t len = strlen(safeTitle);
  tft_.setTextSize(2);
  tft_.setTextColor(kColorTextPrimary, kColorBg);

  if (len <= 19U) {
    const int16_t titleW = static_cast<int16_t>(len) * 12;
    int16_t titleX = (TFT_WIDTH - titleW) / 2;
    if (titleX < 4) titleX = 4;
    tft_.setCursor(titleX, 88);
    tft_.print(safeTitle);
  } else {
    // Wrap cleanly at the last space <= 18 chars so both lines stay centered at size 2.
    size_t split = 18U;
    for (size_t i = 18U; i > 0; --i) {
      if (safeTitle[i] == ' ') {
        split = i;
        break;
      }
    }
    char line1[24]{};
    const size_t n1 = (split < sizeof(line1) - 1U) ? split : sizeof(line1) - 1U;
    memcpy(line1, safeTitle, n1);
    line1[n1] = '\0';

    const char* line2 = safeTitle + split;
    while (*line2 == ' ') ++line2;

    const int16_t w1 = static_cast<int16_t>(strlen(line1)) * 12;
    const int16_t w2 = static_cast<int16_t>(strlen(line2)) * 12;
    int16_t x1 = (TFT_WIDTH - w1) / 2;
    int16_t x2 = (TFT_WIDTH - w2) / 2;
    if (x1 < 4) x1 = 4;
    if (x2 < 4) x2 = 4;

    tft_.setCursor(x1, 80);
    tft_.print(line1);
    tft_.setCursor(x2, 102);
    tft_.print(line2);
  }
}

void PlayerUI::drawBarSlice(int16_t x, uint16_t fromH, uint16_t toH) {
  if (toH <= fromH) {
    return;
  }

  // Split growing slice across 3 vertical color bands (low/mid/high)
  auto paintBand = [&](uint16_t lo, uint16_t hi, uint16_t color) {
    const uint16_t a = (fromH > lo) ? fromH : lo;
    const uint16_t b = (toH < hi) ? toH : hi;
    if (b > a) {
      tft_.fillRect(x, kVisBottom - static_cast<int16_t>(b), kBarWidth,
                    static_cast<int16_t>(b - a), color);
    }
  };

  paintBand(0, kBarMidThresh, kColorBarLow);
  paintBand(kBarMidThresh, kBarHighThresh, kColorBarMid);
  paintBand(kBarHighThresh, kVisHeight, kColorBarHigh);
}

void PlayerUI::drawVisualizer(const uint8_t bars[VISUALIZER_BARS]) {
  for (size_t i = 0; i < VISUALIZER_BARS; ++i) {
    uint8_t pct = bars[i];
    if (pct > 100U) pct = 100U;

    const uint16_t newH = static_cast<uint16_t>((static_cast<uint32_t>(pct) * kVisHeight) / 100U);
    const uint16_t oldH = lastBarHeights_[i];
    if (newH == oldH) {
      continue;
    }

    const int16_t x = kVisLeft + static_cast<int16_t>(i) * kBarPitch;
    if (newH < oldH) {
      tft_.fillRect(x, kVisBottom - static_cast<int16_t>(oldH), kBarWidth,
                    static_cast<int16_t>(oldH - newH), kColorBg);
    } else {
      drawBarSlice(x, oldH, newH);
    }
    lastBarHeights_[i] = newH;
  }
}

void PlayerUI::drawProgress(uint32_t positionMs, uint32_t durationMs) {
  uint16_t newFillW = 0;
  if (durationMs > 0) {
    uint64_t scaled = (static_cast<uint64_t>(positionMs) * kProgInnerW) / durationMs;
    if (scaled > kProgInnerW) scaled = kProgInnerW;
    newFillW = static_cast<uint16_t>(scaled);
  }

  if (newFillW == lastProgFillW_) {
    return;
  }

  if (newFillW > lastProgFillW_) {
    tft_.fillRect(kProgInnerX + static_cast<int16_t>(lastProgFillW_), kProgInnerY,
                  static_cast<int16_t>(newFillW - lastProgFillW_), kProgInnerH,
                  kColorCyan);
  } else {
    tft_.fillRect(kProgInnerX + static_cast<int16_t>(newFillW), kProgInnerY,
                  static_cast<int16_t>(lastProgFillW_ - newFillW), kProgInnerH,
                  kColorProgBg);
  }
  lastProgFillW_ = newFillW;
}

void PlayerUI::formatTime(uint32_t totalSeconds, char out[6]) {
  uint32_t mins = totalSeconds / 60U;
  if (mins > 99U) mins = 99U;
  const uint32_t secs = totalSeconds % 60U;
  snprintf(out, 6, "%02lu:%02lu", static_cast<unsigned long>(mins),
           static_cast<unsigned long>(secs));
}

void PlayerUI::drawTimeRow(uint32_t positionMs, uint32_t durationMs) {
  const uint32_t posSec = positionMs / 1000U;
  const uint32_t durSec = durationMs / 1000U;
  char buf[6];

  if (posSec != lastPosSec_) {
    formatTime(posSec, buf);
    tft_.setTextSize(2);
    tft_.setTextColor(kColorTextPrimary, kColorBg);
    tft_.setCursor(kProgX, kTimeY);
    tft_.print(buf);
    lastPosSec_ = posSec;
  }

  if (durSec != lastDurSec_) {
    formatTime(durSec, buf);
    tft_.setTextSize(2);
    tft_.setTextColor(kColorTextMuted, kColorBg);
    tft_.setCursor(TFT_WIDTH - kProgX - 60, kTimeY);
    tft_.print(buf);
    lastDurSec_ = durSec;
  }
}

void PlayerUI::render(const PlayerSnapshot& snap) {
  if (!hasRendered_ || snap.status != lastStatus_) {
    drawStatus(snap.status);
    lastStatus_ = snap.status;
  }

  if (!hasRendered_ || snap.volumePct != lastVolumePct_) {
    drawVolume(snap.volumePct);
    lastVolumePct_ = snap.volumePct;
  }

  if (!hasRendered_ || snap.trackIndex != lastTrackIndex_ ||
      snap.trackCount != lastTrackCount_ || snap.effect != lastEffect_ ||
      snap.trackTitle != lastTrackTitle_) {
    drawTrackInfo(snap.trackIndex, snap.trackCount, snap.effect, snap.trackTitle);
    lastTrackIndex_ = snap.trackIndex;
    lastTrackCount_ = snap.trackCount;
    lastEffect_ = snap.effect;
    lastTrackTitle_ = snap.trackTitle;
  }

  drawVisualizer(snap.bars);
  drawProgress(snap.positionMs, snap.durationMs);
  drawTimeRow(snap.positionMs, snap.durationMs);
  hasRendered_ = true;
}
