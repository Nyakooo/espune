#include "player_ui.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "font_zcool_kuaile_16.h"

namespace {

// 清爽淡蓝正太卡通配色 (Fresh Sky-Blue Cartoon Palette)
constexpr uint16_t kColBgDeep     = 0x08C5;  // #0A182A Deep Sky Navy
constexpr uint16_t kColCard       = 0x1188;  // #133044 Crisp Cartoon Slate-Blue Card
constexpr uint16_t kColCardBorder = 0x22AC;  // #225466 Soft Cartoon Card Outline
constexpr uint16_t kColPillFill   = 0x1A6C;  // #1C4C66 Active Sky-Blue Jelly Pill
constexpr uint16_t kColSky        = 0x5E5F;  // #5CC8FF Primary Fresh Sky Blue
constexpr uint16_t kColIce        = 0xAF3F;  // #A8E6FF Glossy Ice Blue Highlight
constexpr uint16_t kColSunny      = 0xFEA9;  // #FFD44A Sunny Cartoon Yellow
constexpr uint16_t kColMint       = 0x4F36;  // #4CE6B2 Fresh Mint
constexpr uint16_t kColAzure      = 0x3C9F;  // #3892FF Vivid Azure
constexpr uint16_t kColCoral      = 0xFAAC;  // #FF5566 Soft Reject Red
constexpr uint16_t kColTextMain   = 0xFFFF;  // #FFFFFF Crisp White
constexpr uint16_t kColTextSoft   = 0xDF7F;  // #DCEDFF Soft Sky White
constexpr uint16_t kColTextMuted  = 0x8594;  // #84B2A4 Muted Sky Gray
constexpr uint16_t kColTextDim    = 0x4B50;  // #4A6A82 Dim Slate

uint32_t nextUtf8Codepoint(const char*& p) {
  const uint8_t c0 = static_cast<uint8_t>(*p);
  if (c0 == 0) return 0;
  if (c0 < 0x80U) {
    ++p;
    return c0;
  }
  if ((c0 & 0xE0U) == 0xC0U && p[1] != '\0') {
    const uint32_t cp = ((c0 & 0x1FU) << 6) | (static_cast<uint8_t>(p[1]) & 0x3FU);
    p += 2;
    return cp;
  }
  if ((c0 & 0xF0U) == 0xE0U && p[1] != '\0' && p[2] != '\0') {
    const uint32_t cp = ((c0 & 0x0FU) << 12) |
                        ((static_cast<uint8_t>(p[1]) & 0x3FU) << 6) |
                        (static_cast<uint8_t>(p[2]) & 0x3FU);
    p += 3;
    return cp;
  }
  if ((c0 & 0xF8U) == 0xF0U && p[1] != '\0' && p[2] != '\0' && p[3] != '\0') {
    const uint32_t cp = ((c0 & 0x07U) << 18) |
                        ((static_cast<uint8_t>(p[1]) & 0x3FU) << 12) |
                        ((static_cast<uint8_t>(p[2]) & 0x3FU) << 6) |
                        (static_cast<uint8_t>(p[3]) & 0x3FU);
    p += 4;
    return cp;
  }
  ++p;
  return '?';
}

const AaGlyph* findAaGlyph(uint32_t cp) {
  if (cp > 0xFFFFU) return nullptr;
  const uint16_t target = static_cast<uint16_t>(cp);
  int32_t lo = 0;
  int32_t hi = static_cast<int32_t>(kZcoolKuaileGlyphCount) - 1;
  while (lo <= hi) {
    const int32_t mid = lo + ((hi - lo) >> 1);
    const uint16_t mcp = kZcoolKuaileGlyphs[mid].cp;
    if (mcp == target) return &kZcoolKuaileGlyphs[mid];
    if (mcp < target) lo = mid + 1;
    else hi = mid - 1;
  }
  return nullptr;
}

int16_t drawAaGlyphToCanvas(PsramCanvas16& canvas, const AaGlyph& g,
                            int16_t penX, int16_t baselineY, uint16_t fg,
                            int16_t clipLeft, int16_t clipRight) {
  uint16_t* fb = canvas.buffer();
  if (fb == nullptr || g.w == 0 || g.h == 0) {
    return g.xAdv;
  }
  const int16_t x0 = penX + g.xOff;
  const int16_t y0 = baselineY + g.yOff;
  const uint8_t* data = kZcoolKuaileBitmap + g.offset;
  uint32_t pixIdx = 0;

  for (int16_t row = 0; row < g.h; ++row) {
    const int16_t py = y0 + row;
    if (py < 0 || py >= TFT_HEIGHT) {
      pixIdx += g.w;
      continue;
    }
    uint16_t* dstRow = fb + static_cast<size_t>(py) * TFT_WIDTH;
    for (int16_t col = 0; col < g.w; ++col) {
      const uint8_t byteVal = data[pixIdx >> 1];
      const uint8_t a4 = (pixIdx & 1U) ? (byteVal & 0x0FU) : (byteVal >> 4);
      ++pixIdx;
      if (a4 == 0) continue;
      const int16_t px = x0 + col;
      if (px < clipLeft || px >= clipRight || px < 0 || px >= TFT_WIDTH) continue;
      if (a4 >= 15) {
        dstRow[px] = fg;
      } else {
        dstRow[px] = PsramCanvas16::blend565(dstRow[px], fg, static_cast<uint8_t>(a4 * 17U));
      }
    }
  }
  return g.xAdv;
}

const char* effectDescription(AudioEffect fx) {
  switch (fx) {
    case AudioEffect::Original:  return "无染色直出 · 还原母带细节";
    case AudioEffect::Bass:      return "饱满低频下潜 · 动感弹跳";
    case AudioEffect::Livehouse: return "近场舞台混响 · 人声通透";
    case AudioEffect::Space3D:   return "立体声场拓宽 · 环绕沉浸";
    default:                     return "";
  }
}

const char* effectShortTag(AudioEffect fx) {
  switch (fx) {
    case AudioEffect::Original:  return "PURE";
    case AudioEffect::Bass:      return "BASS";
    case AudioEffect::Livehouse: return "LIVE";
    case AudioEffect::Space3D:   return "3D";
    default:                     return "DSP";
  }
}

}  // namespace

PlayerUI::PlayerUI()
    : canvas_(TFT_WIDTH, TFT_HEIGHT) {
  // Crisp single-bounce springs (damping ratio ~0.74: one subtle overshoot, zero wobble!)
  pageSlideSpring_.stiffness = 400.0f;
  pageSlideSpring_.damping = 32.0f;

  homeCursorSpring_.stiffness = 440.0f;
  homeCursorSpring_.damping = 31.0f;

  browserCursorSpring_.stiffness = 460.0f;
  browserCursorSpring_.damping = 32.0f;

  browserScrollSpring_.stiffness = 340.0f;
  browserScrollSpring_.damping = 32.0f;

  effectsCursorSpring_.stiffness = 440.0f;
  effectsCursorSpring_.damping = 31.0f;

  sysCursorSpring_.stiffness = 440.0f;
  sysCursorSpring_.damping = 31.0f;
  sysCursorSpring_.snap(118.0f);

  lyricScrollSpring_.stiffness = 300.0f;
  lyricScrollSpring_.damping = 30.0f;

  coverBounceSpring_.stiffness = 420.0f;
  coverBounceSpring_.damping = 30.0f;

  hudYSpring_.stiffness = 400.0f;
  hudYSpring_.damping = 29.0f;
  hudYSpring_.snap(-44.0f);

  // Fresh Sky-Blue default accent (#5CC8FF)
  accentRSpring_.stiffness = 120.0f;
  accentRSpring_.damping = 20.0f;
  accentRSpring_.snap(92.0f);

  accentGSpring_.stiffness = 120.0f;
  accentGSpring_.damping = 20.0f;
  accentGSpring_.snap(200.0f);

  accentBSpring_.stiffness = 120.0f;
  accentBSpring_.damping = 20.0f;
  accentBSpring_.snap(255.0f);
}

PlayerUI::~PlayerUI() {
  if (posterBg_ != nullptr) {
    free(posterBg_);
    posterBg_ = nullptr;
  }
}

void PlayerUI::begin() {
  const bool dispOk = display_.begin();
  const bool canvasOk = canvas_.begin();
  const size_t bgBytes = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT * sizeof(uint16_t);
  if (psramFound()) {
    posterBg_ = static_cast<uint16_t*>(ps_malloc(bgBytes));
  }
  if (posterBg_ == nullptr) {
    posterBg_ = static_cast<uint16_t*>(malloc(bgBytes));
  }

  u8g2_.begin(canvas_);
  u8g2_.setFontDirection(0);
  setTransparentFont(u8g2_font_wqy16_t_gb2312);

  lastFrameMs_ = millis();
  perfLastLogMs_ = lastFrameMs_;
  Serial.printf("[UI] ST7789 Ping-Pong DMA=%s | PSRAM Canvas=%s (%ux%u, psram=%u, SPI=%luMHz)\n",
                dispOk ? "OK" : "FAIL",
                canvasOk ? "OK" : "FAIL",
                static_cast<unsigned>(TFT_WIDTH),
                static_cast<unsigned>(TFT_HEIGHT),
                static_cast<unsigned>(canvas_.usingPsram() ? 1 : 0),
                static_cast<unsigned long>(TFT_SPI_FREQ / 1000000UL));
}

float PlayerUI::stepTime() {
  const uint32_t now = millis();
  float dt = static_cast<float>(now - lastFrameMs_) * 0.001f;
  lastFrameMs_ = now;
  if (dt < 0.004f) dt = 0.004f;
  if (dt > 0.05f) dt = 0.05f;
  return dt;
}

void PlayerUI::setBleUiState(bool connected, bool pendingApproval, bool allowSelected,
                             const char* pendingName) {
  bleConnected_ = connected;
  blePendingApproval_ = pendingApproval;
  bleAllowSelected_ = allowSelected;
  if (pendingName != nullptr) {
    snprintf(blePendingName_, sizeof(blePendingName_), "%s", pendingName);
  } else {
    blePendingName_[0] = '\0';
  }
}

void PlayerUI::setBleForgetModal(bool active, bool confirmYes, const char* targetAddr,
                                 const char* targetName) {
  bleForgetActive_ = active;
  bleForgetYes_ = confirmYes;
  if (targetAddr != nullptr) {
    snprintf(bleForgetAddr_, sizeof(bleForgetAddr_), "%s", targetAddr);
  } else {
    bleForgetAddr_[0] = '\0';
  }
  if (targetName != nullptr) {
    snprintf(bleForgetName_, sizeof(bleForgetName_), "%s", targetName);
  } else {
    bleForgetName_[0] = '\0';
  }
}

void PlayerUI::setWifiForgetModal(bool active, bool confirmYes, const char* targetSsid) {
  wifiForgetActive_ = active;
  wifiForgetYes_ = confirmYes;
  if (targetSsid != nullptr) {
    snprintf(wifiForgetSsid_, sizeof(wifiForgetSsid_), "%s", targetSsid);
  } else {
    wifiForgetSsid_[0] = '\0';
  }
}

void PlayerUI::drawBleIcon(int16_t cx, int16_t cy, uint16_t color) {
  // Pixel-perfect 45-degree minimalist Bluetooth glyph (7x13, zero stair-stepping)
  canvas_.drawFastVLine(cx, cy - 6, 13, color);
  canvas_.drawLine(cx, cy - 6, cx + 3, cy - 3, color);
  canvas_.drawLine(cx + 3, cy - 3, cx - 3, cy + 3, color);
  canvas_.drawLine(cx, cy + 6, cx + 3, cy + 3, color);
  canvas_.drawLine(cx + 3, cy + 3, cx - 3, cy - 3, color);
}

void PlayerUI::drawBleStatusBadge() {
  if (!bleConnected_) return;
  int16_t cx = 136;
  int16_t cy = 20;
  switch (activeScreen_) {
    case UiScreen::Home:         cx = 151; cy = 21; break;
    case UiScreen::Browser:      cx = 166; cy = 20; break;
    case UiScreen::Player:       cx = 148; cy = 17; break;
    case UiScreen::Effects:      cx = 114; cy = 20; break;
    case UiScreen::SystemInfo:   cx = 220; cy = 20; break;
    case UiScreen::BleDevices:   cx = 220; cy = 20; break;
    case UiScreen::WifiManage:   cx = 220; cy = 20; break;
    default: return;
  }
  drawBleIcon(cx, cy, kColSky);
}

void PlayerUI::drawBleApprovalModal() {
  if (!blePendingApproval_) return;

  // Translucent backdrop dim by blending existing canvas pixels toward deep navy
  uint16_t* buf = canvas_.buffer();
  if (buf != nullptr) {
    constexpr size_t kTotal = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT;
    for (size_t i = 0; i < kTotal; ++i) {
      const uint16_t p = buf[i];
      // Fast 50% darken in RGB565
      buf[i] = (p & 0xF7DE) >> 1;
    }
  }

  constexpr int16_t mx = 18;
  constexpr int16_t my = 80;
  constexpr int16_t mw = TFT_WIDTH - 36;
  constexpr int16_t mh = 160;
  canvas_.fillRoundRect(mx, my, mw, mh, 18, kColCard);
  canvas_.drawRoundRect(mx, my, mw, mh, 18, kColSky);
  canvas_.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 17, kColCardBorder);

  // Top Bluetooth icon badge
  canvas_.fillCircle(TFT_WIDTH / 2, my + 28, 16, kColBgDeep);
  canvas_.drawCircle(TFT_WIDTH / 2, my + 28, 16, kColSky);
  drawBleIcon(TFT_WIDTH / 2, my + 28, kColIce);

  drawUtf8Centered("蓝牙连接请求", TFT_WIDTH / 2, my + 68, kColTextMain);
  if (blePendingName_[0] != '\0') {
    drawUtf8Clipped(blePendingName_, mx + 14, my + 90, mw - 28, kColIce);
  } else {
    drawUtf8Centered("新设备请求遥控播放器", TFT_WIDTH / 2, my + 90, kColTextSoft);
  }

  // Two tactile buttons: 拒绝 (left) | 允许 (right)
  constexpr int16_t btnY = my + 104;
  constexpr int16_t btnW = 82;
  constexpr int16_t btnH = 32;
  constexpr int16_t leftX = mx + 14;
  constexpr int16_t rightX = mx + mw - 14 - btnW;

  const bool denySel = !bleAllowSelected_;
  const bool allowSel = bleAllowSelected_;

  canvas_.fillRoundRect(leftX, btnY, btnW, btnH, 12, denySel ? kColCoral : kColBgDeep);
  canvas_.drawRoundRect(leftX, btnY, btnW, btnH, 12, denySel ? kColTextMain : kColCardBorder);
  drawUtf8Centered("拒绝", leftX + btnW / 2, btnY + 22, denySel ? kColTextMain : kColTextSoft);

  canvas_.fillRoundRect(rightX, btnY, btnW, btnH, 12, allowSel ? kColSky : kColBgDeep);
  canvas_.drawRoundRect(rightX, btnY, btnW, btnH, 12, allowSel ? kColSunny : kColCardBorder);
  drawUtf8Centered("允许", rightX + btnW / 2, btnY + 22, allowSel ? kColTextMain : kColTextSoft);

  drawUtf8Centered("拧选切换 · 短按确认", TFT_WIDTH / 2, my + mh - 6, kColTextMuted);
}

void PlayerUI::drawBleForgetModal() {
  if (!bleForgetActive_) return;

  uint16_t* buf = canvas_.buffer();
  if (buf != nullptr) {
    constexpr size_t kTotal = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT;
    for (size_t i = 0; i < kTotal; ++i) {
      buf[i] = (buf[i] & 0xF7DE) >> 1;
    }
  }

  constexpr int16_t mx = 18;
  constexpr int16_t my = 86;
  constexpr int16_t mw = TFT_WIDTH - 36;
  constexpr int16_t mh = 148;
  canvas_.fillRoundRect(mx, my, mw, mh, 18, kColCard);
  canvas_.drawRoundRect(mx, my, mw, mh, 18, kColCoral);
  canvas_.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 17, kColCardBorder);

  drawUtf8Centered("删除此蓝牙设备?", TFT_WIDTH / 2, my + 28, kColTextMain);

  if (bleForgetName_[0] != '\0') {
    drawUtf8Clipped(bleForgetName_, mx + 14, my + 52, mw - 28, kColIce);
    canvas_.setTextSize(1);
    canvas_.setTextColor(kColTextMuted);
    const int16_t addrW = static_cast<int16_t>(strlen(bleForgetAddr_) * 6);
    canvas_.setCursor((TFT_WIDTH - addrW) / 2, my + 62);
    canvas_.print(bleForgetAddr_);
  } else {
    canvas_.setTextSize(1);
    canvas_.setTextColor(kColIce);
    const int16_t addrW = static_cast<int16_t>(strlen(bleForgetAddr_) * 6);
    canvas_.setCursor((TFT_WIDTH - addrW) / 2, my + 48);
    canvas_.print(bleForgetAddr_);
    drawUtf8Centered("删除后下次需重新授权", TFT_WIDTH / 2, my + 74, kColTextMuted);
  }

  constexpr int16_t btnY = my + 90;
  constexpr int16_t btnW = 82;
  constexpr int16_t btnH = 32;
  constexpr int16_t leftX = mx + 14;
  constexpr int16_t rightX = mx + mw - 14 - btnW;

  const bool cancelSel = !bleForgetYes_;
  const bool delSel = bleForgetYes_;

  canvas_.fillRoundRect(leftX, btnY, btnW, btnH, 12, cancelSel ? kColSky : kColBgDeep);
  canvas_.drawRoundRect(leftX, btnY, btnW, btnH, 12, cancelSel ? kColIce : kColCardBorder);
  drawUtf8Centered("取消", leftX + btnW / 2, btnY + 22, cancelSel ? kColTextMain : kColTextSoft);

  canvas_.fillRoundRect(rightX, btnY, btnW, btnH, 12, delSel ? kColCoral : kColBgDeep);
  canvas_.drawRoundRect(rightX, btnY, btnW, btnH, 12, delSel ? kColSunny : kColCardBorder);
  drawUtf8Centered("删除", rightX + btnW / 2, btnY + 22, delSel ? kColTextMain : kColTextSoft);

  drawUtf8Centered("拧选切换 · 短按确认", TFT_WIDTH / 2, my + mh - 6, kColTextMuted);
}

void PlayerUI::drawWifiForgetModal() {
  if (!wifiForgetActive_) return;

  uint16_t* buf = canvas_.buffer();
  if (buf != nullptr) {
    constexpr size_t kTotal = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT;
    for (size_t i = 0; i < kTotal; ++i) {
      buf[i] = (buf[i] & 0xF7DE) >> 1;
    }
  }

  constexpr int16_t mx = 18;
  constexpr int16_t my = 86;
  constexpr int16_t mw = TFT_WIDTH - 36;
  constexpr int16_t mh = 148;
  canvas_.fillRoundRect(mx, my, mw, mh, 18, kColCard);
  canvas_.drawRoundRect(mx, my, mw, mh, 18, kColCoral);
  canvas_.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 17, kColCardBorder);

  drawUtf8Centered("Wi-Fi 操作", TFT_WIDTH / 2, my + 30, kColTextMain);
  drawUtf8Clipped(wifiForgetSsid_, mx + 18, my + 56, mw - 36, kColIce);
  drawUtf8Centered("连接此路由器或删除记录", TFT_WIDTH / 2, my + 76, kColTextMuted);

  constexpr int16_t btnY = my + 90;
  constexpr int16_t btnW = 82;
  constexpr int16_t btnH = 32;
  constexpr int16_t leftX = mx + 14;
  constexpr int16_t rightX = mx + mw - 14 - btnW;

  const bool connSel = !wifiForgetYes_;
  const bool delSel = wifiForgetYes_;

  canvas_.fillRoundRect(leftX, btnY, btnW, btnH, 12, connSel ? kColSky : kColBgDeep);
  canvas_.drawRoundRect(leftX, btnY, btnW, btnH, 12, connSel ? kColIce : kColCardBorder);
  drawUtf8Centered("连接", leftX + btnW / 2, btnY + 22, connSel ? kColTextMain : kColTextSoft);

  canvas_.fillRoundRect(rightX, btnY, btnW, btnH, 12, delSel ? kColCoral : kColBgDeep);
  canvas_.drawRoundRect(rightX, btnY, btnW, btnH, 12, delSel ? kColSunny : kColCardBorder);
  drawUtf8Centered("删除", rightX + btnW / 2, btnY + 22, delSel ? kColTextMain : kColTextSoft);

  drawUtf8Centered("短按确认 · 长按取消", TFT_WIDTH / 2, my + mh - 6, kColTextMuted);
}

void PlayerUI::finishFrame(uint32_t frameStartUs, float dt) {
  // Layer 1: Top navigation bar status badge (always below popups & modals)
  drawBleStatusBadge();
  // Layer 2: Floating HUD popups (Volume OSD / Toast)
  if (dt >= 0.0f) {
    drawFloatingHud(dt);
  }
  // Layer 3: Blocking confirmation modals (highest z-order)
  drawBleApprovalModal();
  drawBleForgetModal();
  drawWifiForgetModal();
  const uint32_t pushStartUs = micros();
  canvas_.pushToDisplay(display_);
  const uint32_t endUs = micros();

  perfAccumDrawUs_ += (pushStartUs - frameStartUs);
  perfAccumPushUs_ += (endUs - pushStartUs);
  ++perfFrames_;

  const uint32_t now = millis();
  if (perfFrames_ > 0 && (now - perfLastLogMs_) >= 4000UL) {
    const uint32_t avgDrawMs = (perfAccumDrawUs_ / perfFrames_) / 1000U;
    const uint32_t avgPushMs = (perfAccumPushUs_ / perfFrames_) / 1000U;
    const uint32_t avgTotalMs = ((perfAccumDrawUs_ + perfAccumPushUs_) / perfFrames_) / 1000U;
    const uint32_t fps = (perfFrames_ * 1000U) / (now - perfLastLogMs_);
    Serial.printf("[PERF] draw=%lums push=%lums total=%lums (%lu FPS)\n",
                  static_cast<unsigned long>(avgDrawMs),
                  static_cast<unsigned long>(avgPushMs),
                  static_cast<unsigned long>(avgTotalMs),
                  static_cast<unsigned long>(fps));
    perfAccumDrawUs_ = 0;
    perfAccumPushUs_ = 0;
    perfFrames_ = 0;
    perfLastLogMs_ = now;
  }
}

void PlayerUI::onScreenEnter(UiScreen screen, int16_t slideDir) {
  activeScreen_ = screen;
  pageSlideSpring_.snap(static_cast<float>(slideDir * 28));
  pageSlideSpring_.setTarget(0.0f);
  if (screen == UiScreen::BleDevices || screen == UiScreen::WifiManage) {
    effectsCursorSpring_.snap(44.0f);
    effectsCursorSpring_.setTarget(44.0f);
  }
}

void PlayerUI::triggerVolumeHud(uint8_t volumePct) {
  hudKind_ = HudKind::Volume;
  hudVolumePct_ = volumePct;
  hudExpireMs_ = millis() + 1200UL;
  hudYSpring_.setTarget(10.0f);
  hudYSpring_.impulse(45.0f);
}

void PlayerUI::triggerSeekHud(int32_t deltaSec, uint32_t targetMs, uint32_t durationMs) {
  hudKind_ = HudKind::Seek;
  hudSeekDeltaSec_ = deltaSec;
  hudSeekTargetMs_ = targetMs;
  hudSeekDurationMs_ = durationMs;
  hudExpireMs_ = millis() + 1200UL;
  hudYSpring_.setTarget(10.0f);
  hudYSpring_.impulse(45.0f);
}

void PlayerUI::triggerToast(const char* text) {
  if (text == nullptr) return;
  hudKind_ = HudKind::Toast;
  snprintf(hudToast_, sizeof(hudToast_), "%s", text);
  hudExpireMs_ = millis() + 1350UL;
  hudYSpring_.setTarget(10.0f);
  hudYSpring_.impulse(50.0f);
}

void PlayerUI::triggerCoverBounce() {
  coverBounceSpring_.setTarget(0.0f);
  coverBounceSpring_.impulse(110.0f);
}

void PlayerUI::cycleMaskOpacity() {
  static constexpr uint8_t kLevels[5] = {115, 140, 165, 192, 218};
  uint8_t next = kLevels[0];
  for (int i = 0; i < 5; ++i) {
    if (maskAlpha_ < kLevels[i]) {
      next = kLevels[i];
      break;
    }
  }
  maskAlpha_ = next;
  cachedMaskAlpha_ = 0;
}

void PlayerUI::adjustMaskOpacity(int32_t deltaPct) {
  int32_t pct = static_cast<int32_t>(maskOpacityPct()) + deltaPct;
  if (pct < 20) pct = 20;
  if (pct > 90) pct = 90;
  setMaskOpacityPct(static_cast<uint8_t>(pct));
}

void PlayerUI::setMaskOpacityPct(uint8_t pct) {
  if (pct < 20) pct = 20;
  if (pct > 90) pct = 90;
  maskAlpha_ = static_cast<uint8_t>((static_cast<uint32_t>(pct) * 255U + 50U) / 100U);
  cachedMaskAlpha_ = 0;
}

void PlayerUI::cycleUserBrightness() {
  static constexpr uint8_t kLevels[5] = {20, 40, 60, 80, 100};
  uint8_t next = kLevels[0];
  for (int i = 0; i < 5; ++i) {
    if (userBrightnessPct_ < kLevels[i]) {
      next = kLevels[i];
      break;
    }
  }
  userBrightnessPct_ = next;
  display_.setBrightness(userBrightnessPct_);
}

void PlayerUI::adjustUserBrightness(int32_t deltaPct) {
  int32_t pct = static_cast<int32_t>(userBrightnessPct_) + deltaPct;
  if (pct < 10) pct = 10;
  if (pct > 100) pct = 100;
  setUserBrightnessPct(static_cast<uint8_t>(pct));
}

void PlayerUI::setUserBrightnessPct(uint8_t pct) {
  if (pct < 10) pct = 10;
  if (pct > 100) pct = 100;
  userBrightnessPct_ = pct;
  display_.setBrightness(userBrightnessPct_);
}

bool PlayerUI::isAnimating() const {
  return !pageSlideSpring_.isSettled() ||
         !homeCursorSpring_.isSettled() ||
         !browserCursorSpring_.isSettled() ||
         !browserScrollSpring_.isSettled() ||
         !effectsCursorSpring_.isSettled() ||
         !sysCursorSpring_.isSettled() ||
         !lyricScrollSpring_.isSettled() ||
         !coverBounceSpring_.isSettled() ||
         !hudYSpring_.isSettled() ||
         hudKind_ != HudKind::None;
}

void PlayerUI::updateAccentSprings(const CoverArt* cover, float dt) {
  // Dynamically adapt to album cover theme color when available; fallback to fresh sky-blue (#5CC8FF)
  const bool hasCover = (cover != nullptr && cover->hasCover());
  accentRSpring_.setTarget(hasCover ? static_cast<float>(cover->accentR()) : 92.0f);
  accentGSpring_.setTarget(hasCover ? static_cast<float>(cover->accentG()) : 200.0f);
  accentBSpring_.setTarget(hasCover ? static_cast<float>(cover->accentB()) : 255.0f);
  accentRSpring_.step(dt);
  accentGSpring_.step(dt);
  accentBSpring_.step(dt);
}

void PlayerUI::ensurePosterBackground(const CoverArt* cover, bool deepMask) {
  if (posterBg_ == nullptr) return;
  const bool hasCover = (cover != nullptr && cover->hasCover() && cover->rgb565Pixels() != nullptr);
  const uint32_t rev = (cover != nullptr) ? cover->revision() : 0U;
  const uint8_t effectiveMask = deepMask ? static_cast<uint8_t>(maskAlpha_ + ((255 - maskAlpha_) / 2))
                                         : maskAlpha_;

  if (cachedCoverRev_ == rev && cachedHasCover_ == hasCover &&
      cachedDeepMask_ == deepMask && cachedMaskAlpha_ == effectiveMask) {
    return;
  }

  cachedCoverRev_ = rev;
  cachedHasCover_ = hasCover;
  cachedDeepMask_ = deepMask;
  cachedMaskAlpha_ = effectiveMask;

  if (hasCover) {
    const uint16_t* src = cover->rgb565Pixels();
    constexpr int32_t kSrcSz = CoverArt::kSize;
    constexpr int32_t kCropW = (kSrcSz * TFT_WIDTH) / TFT_HEIGHT;
    constexpr int32_t kCropX0 = (kSrcSz - kCropW) / 2;

    for (int16_t y = 0; y < TFT_HEIGHT; ++y) {
      int32_t scrim = effectiveMask;
      if (y < 48) {
        scrim += ((48 - y) * 30) / 48;
      } else if (y > 240) {
        scrim += ((y - 240) * 46) / 80;
      }
      if (scrim > 238) scrim = 238;
      const uint32_t keep = 256U - static_cast<uint32_t>(scrim);

      const int32_t fy = (static_cast<int32_t>(y) * (kSrcSz - 1) * 256) / (TFT_HEIGHT - 1);
      const int32_t sy0 = fy >> 8;
      const int32_t sy1 = (sy0 + 1 < kSrcSz) ? (sy0 + 1) : sy0;
      const int32_t wy = fy & 0xFF;
      const int32_t iwy = 256 - wy;

      const uint16_t* row0 = src + static_cast<size_t>(sy0) * kSrcSz;
      const uint16_t* row1 = src + static_cast<size_t>(sy1) * kSrcSz;
      uint16_t* dst = posterBg_ + static_cast<size_t>(y) * TFT_WIDTH;

      for (int16_t x = 0; x < TFT_WIDTH; ++x) {
        const int32_t fx = (kCropX0 * 256) + (static_cast<int32_t>(x) * (kCropW - 1) * 256) / (TFT_WIDTH - 1);
        const int32_t sx0 = fx >> 8;
        const int32_t sx1 = (sx0 + 1 < kSrcSz) ? (sx0 + 1) : sx0;
        const int32_t wx = fx & 0xFF;
        const int32_t iwx = 256 - wx;

        const uint16_t c00 = row0[sx0];
        const uint16_t c10 = row0[sx1];
        const uint16_t c01 = row1[sx0];
        const uint16_t c11 = row1[sx1];

        const uint32_t r0 = (((c00 >> 11) & 0x1FU) * iwx + ((c10 >> 11) & 0x1FU) * wx) >> 8;
        const uint32_t r1 = (((c01 >> 11) & 0x1FU) * iwx + ((c11 >> 11) & 0x1FU) * wx) >> 8;
        const uint32_t r  = (((r0 * iwy + r1 * wy) >> 8) * keep) >> 8;

        const uint32_t g0 = (((c00 >> 5) & 0x3FU) * iwx + ((c10 >> 5) & 0x3FU) * wx) >> 8;
        const uint32_t g1 = (((c01 >> 5) & 0x3FU) * iwx + ((c11 >> 5) & 0x3FU) * wx) >> 8;
        const uint32_t g  = (((g0 * iwy + g1 * wy) >> 8) * keep) >> 8;

        const uint32_t b0 = ((c00 & 0x1FU) * iwx + (c10 & 0x1FU) * wx) >> 8;
        const uint32_t b1 = ((c01 & 0x1FU) * iwx + (c11 & 0x1FU) * wx) >> 8;
        const uint32_t b  = (((b0 * iwy + b1 * wy) >> 8) * keep) >> 8;

        dst[x] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
      }
    }
  } else if (!deepMask) {
    // Soft Sky-Blue Mesh Gradient & Luminous Bokeh Orbs ("晴空柔光气泡") when no album cover exists!
    // Harmonizes seamlessly with the sky-blue cartoon UI & ZCOOL KuaiLe font, zero per-frame CPU cost.
    struct Orb {
      float cx, cy, invR2;
      float r, g, b;
    };
    static constexpr Orb kOrbs[4] = {
        { 46.0f,  74.0f, 1.0f / (115.0f * 115.0f),  62.0f, 155.0f, 235.0f },  // Soft sky-blue upper-left
        { 204.0f, 132.0f, 1.0f / (110.0f * 110.0f),  48.0f, 195.0f, 210.0f },  // Fresh ice-mint mid-right
        { 68.0f, 232.0f, 1.0f / (105.0f * 105.0f),  90.0f, 145.0f, 230.0f },  // Gentle azure lower-left
        { 188.0f,  54.0f, 1.0f / ( 72.0f *  72.0f), 115.0f, 108.0f,  46.0f },  // Subtle warm sunny halo top-right
    };

    const uint32_t keep = 256U - static_cast<uint32_t>((effectiveMask * 45U) / 100U);

    for (int16_t y = 0; y < TFT_HEIGHT; ++y) {
      uint16_t* row = posterBg_ + static_cast<size_t>(y) * TFT_WIDTH;
      // Smooth twilight-sky vertical base gradient
      const float fy = static_cast<float>(y) / static_cast<float>(TFT_HEIGHT);
      const float baseR = 14.0f - 6.0f * fy;
      const float baseG = 34.0f - 16.0f * fy;
      const float baseB = 64.0f - 26.0f * fy;

      for (int16_t x = 0; x < TFT_WIDTH; ++x) {
        float r = baseR;
        float g = baseG;
        float b = baseB;

        for (const Orb& o : kOrbs) {
          const float dx = static_cast<float>(x) - o.cx;
          const float dy = static_cast<float>(y) - o.cy;
          const float d2 = (dx * dx + dy * dy) * o.invR2;
          if (d2 < 1.0f) {
            const float falloff = (1.0f - d2) * (1.0f - d2);  // Smooth cubic-like bokeh glow
            r += o.r * falloff;
            g += o.g * falloff;
            b += o.b * falloff;
          }
        }

        uint32_t ir = (static_cast<uint32_t>(r) * keep) >> 8;
        uint32_t ig = (static_cast<uint32_t>(g) * keep) >> 8;
        uint32_t ib = (static_cast<uint32_t>(b) * keep) >> 8;
        if (ir > 255U) ir = 255U;
        if (ig > 255U) ig = 255U;
        if (ib > 255U) ib = 255U;
        row[x] = PsramCanvas16::rgb565(static_cast<uint8_t>(ir),
                                       static_cast<uint8_t>(ig),
                                       static_cast<uint8_t>(ib));
      }
    }
  } else {
    // Crisp Boyish Sky-Blue Cartoon Gradient (#142E52 -> #0B1B33) for menus
    for (int16_t y = 0; y < TFT_HEIGHT; ++y) {
      const uint8_t r = static_cast<uint8_t>(22 - (12 * y) / TFT_HEIGHT);
      const uint8_t g = static_cast<uint8_t>(52 - (28 * y) / TFT_HEIGHT);
      const uint8_t b = static_cast<uint8_t>(88 - (40 * y) / TFT_HEIGHT);
      const uint16_t c = PsramCanvas16::rgb565(r, g, b);
      PsramCanvas16::fillSpan16(posterBg_ + static_cast<size_t>(y) * TFT_WIDTH, TFT_WIDTH, c);
    }
  }
}

void PlayerUI::blitBackground(const CoverArt* cover, bool deepMask) {
  const bool hasCover = (cover != nullptr && cover->hasCover() && cover->rgb565Pixels() != nullptr);
  if (!hasCover && deepMask) {
    // Ultra-fast write-only solid sky-navy fill (avoids 153KB PSRAM-to-PSRAM copy!)
    canvas_.fillScreen(kColBgDeep);
    return;
  }
  ensurePosterBackground(cover, deepMask);
  if (posterBg_ != nullptr && canvas_.buffer() != nullptr) {
    memcpy(canvas_.buffer(), posterBg_,
           static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT * sizeof(uint16_t));
  } else {
    canvas_.fillScreen(kColBgDeep);
  }
}

void PlayerUI::drawJellyPill(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r,
                             uint16_t accent, float velocity) {
  // Subtle velocity-driven stretch (crisp, never mushy)
  float stretch = fabsf(velocity) * 0.007f;
  if (stretch > 3.0f) stretch = 3.0f;
  const int16_t dy = static_cast<int16_t>(stretch * 0.5f);
  const int16_t dx = static_cast<int16_t>(stretch * 0.35f);

  const int16_t px = x + dx;
  const int16_t py = y - dy;
  const int16_t pw = w - dx * 2;
  const int16_t ph = h + dy * 2;

  // Bold sky-blue cartoon capsule with crisp 2px outline + glossy ice-blue highlight bar
  canvas_.fillRoundRect(px, py, pw, ph, r, kColPillFill);
  canvas_.drawRoundRect(px, py, pw, ph, r, accent);
  canvas_.drawRoundRect(px + 1, py + 1, pw - 2, ph - 2, r > 1 ? r - 1 : 0, kColIce);
  // Chunky cartoon left indicator bar
  const int16_t barH = (ph > 16) ? (ph - 16) : (ph - 6);
  canvas_.fillRoundRect(px + 6, py + (ph - barH) / 2, 5, barH, 2, kColSunny);
}

void PlayerUI::drawFloatingHud(float dt) {
  const uint32_t now = millis();
  if (hudKind_ != HudKind::None && now >= hudExpireMs_) {
    hudYSpring_.setTarget(-44.0f);
    if (hudYSpring_.value < -40.0f) {
      hudKind_ = HudKind::None;
    }
  }
  hudYSpring_.step(dt);

  if (hudKind_ == HudKind::None || hudYSpring_.value <= -40.0f) return;

  const int16_t y = static_cast<int16_t>(lroundf(hudYSpring_.value));
  const int16_t w = 188;
  const int16_t h = 32;
  const int16_t x = (TFT_WIDTH - w) / 2;

  const uint16_t hudAccent = PsramCanvas16::rgb565(
      static_cast<uint8_t>(constrain(static_cast<int>(accentRSpring_.value), 0, 255)),
      static_cast<uint8_t>(constrain(static_cast<int>(accentGSpring_.value), 0, 255)),
      static_cast<uint8_t>(constrain(static_cast<int>(accentBSpring_.value), 0, 255)));
  const uint16_t hudLight = PsramCanvas16::blend565(hudAccent, kColTextMain, 110);

  // Crisp cartoon pill HUD tinted with active theme color
  canvas_.fillRoundRect(x, y, w, h, 16, kColBgDeep);
  canvas_.drawRoundRect(x, y, w, h, 16, hudAccent);
  canvas_.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 15, hudLight);

  if (hudKind_ == HudKind::Volume) {
    char pctText[12];
    snprintf(pctText, sizeof(pctText), "%u%%", static_cast<unsigned>(hudVolumePct_));
    drawUtf8("VOL", x + 12, y + 21, hudLight);

    const int16_t barX = x + 48;
    const int16_t barY = y + 11;
    const int16_t barW = 86;
    const int16_t barH = 10;
    canvas_.fillRoundRect(barX, barY, barW, barH, 5, kColCard);
    const int16_t fillW = static_cast<int16_t>((static_cast<uint32_t>(barW) * hudVolumePct_) / 100U);
    if (fillW > 0) {
      canvas_.fillRoundRect(barX, barY, fillW < 8 ? 8 : fillW, barH, 5, hudAccent);
    }
    drawUtf8(pctText, x + 142, y + 21, kColTextMain);
  } else if (hudKind_ == HudKind::Seek) {
    char tBuf[6];
    formatTime(hudSeekTargetMs_ / 1000U, tBuf);
    char label[32];
    snprintf(label, sizeof(label), "%s %+lds  %s",
             hudSeekDeltaSec_ >= 0 ? ">>" : "<<",
             static_cast<long>(hudSeekDeltaSec_),
             tBuf);
    drawUtf8Centered(label, TFT_WIDTH / 2, y + 21, kColTextMain);
  } else if (hudKind_ == HudKind::Toast) {
    drawUtf8Centered(hudToast_, TFT_WIDTH / 2, y + 21, kColTextMain);
  }
}

uint16_t PlayerUI::codecBadgeColor(AudioCodecType codec) {
  switch (codec) {
    case AudioCodecType::Flac: return kColSunny;
    case AudioCodecType::M4a:  return kColIce;
    case AudioCodecType::Aac:  return kColMint;
    case AudioCodecType::Wav:  return kColMint;
    case AudioCodecType::Aiff: return kColSunny;
    case AudioCodecType::Ogg:  return kColAzure;
    case AudioCodecType::Mp3:
    default:                   return kColSky;
  }
}

void PlayerUI::drawCodecBadge(int16_t x, int16_t y, AudioCodecType codec) {
  const char* tag = audioCodecTag(codec);
  const uint16_t col = codecBadgeColor(codec);
  const int16_t tw = static_cast<int16_t>(strlen(tag) * 6 + 10);
  canvas_.fillRoundRect(x, y, tw, 15, 7, kColBgDeep);
  canvas_.drawRoundRect(x, y, tw, 15, 7, col);
  canvas_.setTextSize(1);
  canvas_.setTextColor(col);
  canvas_.setCursor(x + 5, y + 4);
  canvas_.print(tag);
}

void PlayerUI::drawMiniEq(int16_t x, int16_t y, bool playing, uint16_t color) {
  const uint32_t t = millis() / 90U;
  for (int i = 0; i < 3; ++i) {
    int16_t h = 4;
    if (playing) {
      const uint32_t step = (t + i * 2U) & 7U;
      static constexpr int16_t kWave[8] = {4, 7, 11, 13, 10, 6, 9, 12};
      h = kWave[step];
    }
    canvas_.fillRoundRect(x + i * 5, y + (13 - h), 3, h, 1, color);
  }
}

void PlayerUI::drawFolderIcon(int16_t x, int16_t y, uint16_t color) {
  canvas_.fillRoundRect(x, y + 3, 17, 12, 3, color);
  canvas_.fillRoundRect(x, y + 1, 9, 5, 2, color);
  canvas_.drawFastHLine(x + 2, y + 5, 13, kColIce);
}

void PlayerUI::drawMusicIcon(int16_t x, int16_t y, uint16_t color) {
  canvas_.fillCircle(x + 4, y + 12, 3, color);
  canvas_.fillCircle(x + 12, y + 10, 3, color);
  canvas_.fillRect(x + 6, y + 2, 2, 10, color);
  canvas_.fillRect(x + 14, y + 1, 2, 9, color);
  canvas_.fillRect(x + 6, y + 1, 10, 3, color);
}

void PlayerUI::drawUpIcon(int16_t x, int16_t y, uint16_t color) {
  canvas_.fillTriangle(x + 8, y + 2, x + 2, y + 9, x + 14, y + 9, color);
  canvas_.fillRoundRect(x + 6, y + 8, 4, 6, 1, color);
}

void PlayerUI::drawHomeItemIcon(uint8_t index, int16_t cx, int16_t cy, uint16_t color) {
  switch (index) {
    case 0:  // Chunky cartoon play button
      canvas_.fillCircle(cx, cy, 10, kColBgDeep);
      canvas_.drawCircle(cx, cy, 10, color);
      canvas_.fillTriangle(cx - 3, cy - 5, cx - 3, cy + 5, cx + 6, cy, color);
      break;
    case 1:  // Sky-blue cartoon folder
      drawFolderIcon(cx - 8, cy - 7, color);
      break;
    case 2:  // Chunky EQ sliders
      canvas_.fillRoundRect(cx - 6, cy - 7, 3, 14, 1, color);
      canvas_.fillRoundRect(cx - 1, cy - 7, 3, 14, 1, color);
      canvas_.fillRoundRect(cx + 4, cy - 7, 3, 14, 1, color);
      canvas_.fillCircle(cx - 5, cy - 2, 3, kColSunny);
      canvas_.fillCircle(cx, cy + 3, 3, kColIce);
      canvas_.fillCircle(cx + 5, cy - 4, 3, kColMint);
      break;
    case 3:  // Cartoon loop pill
      canvas_.drawRoundRect(cx - 8, cy - 5, 16, 10, 4, color);
      canvas_.fillTriangle(cx + 4, cy - 8, cx + 9, cy - 5, cx + 4, cy - 2, kColSunny);
      canvas_.fillTriangle(cx - 4, cy + 8, cx - 9, cy + 5, cx - 4, cy + 2, kColIce);
      break;
    case 4:  // Cartoon chip / settings badge
      canvas_.fillRoundRect(cx - 8, cy - 8, 16, 16, 5, kColBgDeep);
      canvas_.drawRoundRect(cx - 8, cy - 8, 16, 16, 5, color);
      canvas_.fillCircle(cx, cy, 3, kColSunny);
      break;
    default:
      break;
  }
}

void PlayerUI::setTransparentFont(const uint8_t* font) {
  if (activeFont_ != font) {
    activeFont_ = font;
    u8g2_.setFont(font);
    u8g2_.setFontMode(1);
  }
}

void PlayerUI::selectFontForCodepoint(uint32_t cp) {
  // Fast zero-Flash-lookup primary font selection; fallback happens only if drawGlyph() returns 0!
  if (cp < 0x0080U) {
    setTransparentFont(u8g2_font_wqy16_t_gb2312);
  } else if (cp >= 0xAC00U && cp <= 0xD7AFU) {
    setTransparentFont(u8g2_font_unifont_t_korean2);
  } else if ((cp >= 0x3040U && cp <= 0x30FFU) || (cp >= 0x31F0U && cp <= 0x31FFU)) {
    setTransparentFont(u8g2_font_unifont_t_japanese3);
  } else if (cp >= 0x4E00U && cp <= 0x9FFFU) {
    setTransparentFont(u8g2_font_wqy16_t_gb2312);
  } else {
    setTransparentFont(u8g2_font_unifont_t_latin);
  }
}

int16_t PlayerUI::measureUtf8Width(const char* text) {
  if (text == nullptr) return 0;
  int16_t width = 0;
  const char* p = text;
  while (*p != '\0') {
    const uint32_t cp = nextUtf8Codepoint(p);
    if (cp == 0) break;
    const AaGlyph* g = findAaGlyph(cp);
    width += (g != nullptr) ? static_cast<int16_t>(g->xAdv) : ((cp < 0x80U) ? 8 : 16);
  }
  return width;
}

void PlayerUI::drawUtf8(const char* text, int16_t x, int16_t baselineY, uint16_t fg) {
  if (text == nullptr) return;
  u8g2_.setForegroundColor(fg);
  int16_t curX = x;
  const char* p = text;
  while (*p != '\0') {
    const uint32_t cp = nextUtf8Codepoint(p);
    if (cp == 0) break;
    const AaGlyph* g = findAaGlyph(cp);
    if (g != nullptr) {
      curX += drawAaGlyphToCanvas(canvas_, *g, curX, baselineY, fg, 0, TFT_WIDTH);
    } else {
      selectFontForCodepoint(cp);
      int16_t gw = 0;
      if (curX >= -16 && curX < TFT_WIDTH) {
        gw = u8g2_.drawGlyph(curX, baselineY, static_cast<uint16_t>(cp));
        if (gw == 0 && cp >= 0x80U) {
          setTransparentFont(u8g2_font_unifont_t_chinese3);
          gw = u8g2_.drawGlyph(curX, baselineY, static_cast<uint16_t>(cp));
        }
      }
      if (gw <= 0) gw = (cp < 0x80U) ? 8 : 16;
      curX += gw;
    }
  }
}

void PlayerUI::drawUtf8Centered(const char* text, int16_t cx, int16_t baselineY, uint16_t fg) {
  const int16_t w = measureUtf8Width(text);
  drawUtf8(text, cx - w / 2, baselineY, fg);
}

void PlayerUI::drawUtf8Clipped(const char* text, int16_t x, int16_t baselineY,
                               int16_t maxWidth, uint16_t fg) {
  if (text == nullptr || maxWidth <= 0) return;
  u8g2_.setForegroundColor(fg);
  int16_t curX = x;
  const int16_t limitX = x + maxWidth;
  const char* p = text;
  while (*p != '\0') {
    const uint32_t cp = nextUtf8Codepoint(p);
    if (cp == 0) break;
    const AaGlyph* g = findAaGlyph(cp);
    const int16_t estW = (g != nullptr) ? static_cast<int16_t>(g->xAdv) : ((cp < 0x80U) ? 8 : 16);
    if (curX + estW > limitX) {
      if (limitX - curX >= 10) {
        const AaGlyph* dot = findAaGlyph('.');
        if (dot != nullptr) {
          curX += drawAaGlyphToCanvas(canvas_, *dot, curX, baselineY, fg, x, limitX);
          drawAaGlyphToCanvas(canvas_, *dot, curX, baselineY, fg, x, limitX);
        }
      }
      break;
    }
    if (g != nullptr) {
      curX += drawAaGlyphToCanvas(canvas_, *g, curX, baselineY, fg, x, limitX);
    } else {
      selectFontForCodepoint(cp);
      int16_t gw = u8g2_.drawGlyph(curX, baselineY, static_cast<uint16_t>(cp));
      if (gw == 0 && cp >= 0x80U) {
        setTransparentFont(u8g2_font_unifont_t_chinese3);
        gw = u8g2_.drawGlyph(curX, baselineY, static_cast<uint16_t>(cp));
      }
      if (gw <= 0) gw = estW;
      curX += gw;
    }
  }
}

void PlayerUI::drawUtf8Marquee(const char* text, int16_t x, int16_t baselineY,
                               int16_t maxWidth, uint16_t fg, uint32_t nowMs) {
  if (text == nullptr) return;
  const int16_t fullW = measureUtf8Width(text);
  if (fullW <= maxWidth) {
    drawUtf8(text, x + (maxWidth - fullW) / 2, baselineY, fg);
    return;
  }

  if (lastMarqueeText_ != text) {
    lastMarqueeText_ = text;
    marqueeStartMs_ = nowMs;
  }

  const uint32_t elapsed = nowMs - marqueeStartMs_;
  const int16_t overflow = fullW - maxWidth;
  int16_t scrollPx = 0;
  if (elapsed > 1200U) {
    const uint32_t moveDur = static_cast<uint32_t>(overflow) * 28U;
    const uint32_t cycle = moveDur + 2600U;
    const uint32_t t = (elapsed - 1200U) % cycle;
    if (t < moveDur) {
      scrollPx = static_cast<int16_t>(t / 28U);
    } else if (t < moveDur + 1300U) {
      scrollPx = overflow;
    } else {
      scrollPx = 0;
    }
  }

  u8g2_.setForegroundColor(fg);
  int16_t curX = x - scrollPx;
  const int16_t rightEdge = x + maxWidth;
  const char* p = text;
  while (*p != '\0') {
    const uint32_t cp = nextUtf8Codepoint(p);
    if (cp == 0) break;
    const AaGlyph* g = findAaGlyph(cp);
    const int16_t estW = (g != nullptr) ? static_cast<int16_t>(g->xAdv) : ((cp < 0x80U) ? 8 : 16);
    if (g != nullptr) {
      if (curX + estW > x && curX < rightEdge) {
        drawAaGlyphToCanvas(canvas_, *g, curX, baselineY, fg, x, rightEdge);
      }
      curX += estW;
    } else if (curX >= x && curX + estW <= rightEdge) {
      selectFontForCodepoint(cp);
      int16_t gw = u8g2_.drawGlyph(curX, baselineY, static_cast<uint16_t>(cp));
      curX += (gw > 0) ? gw : estW;
    } else {
      curX += estW;
    }
  }
}

void PlayerUI::formatTime(uint32_t totalSeconds, char out[6]) {
  const uint32_t mins = totalSeconds / 60U;
  const uint32_t secs = totalSeconds % 60U;
  snprintf(out, 6, "%02lu:%02lu",
           static_cast<unsigned long>(mins % 100U),
           static_cast<unsigned long>(secs));
}

void PlayerUI::showMessage(const char* headline, const char* line1, const char* line2,
                           const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  // Use active cover poster or soft sky-blue gradient (never flat solid black)
  blitBackground(cover, false);
  uint16_t* buf = canvas_.buffer();
  if (buf != nullptr) {
    constexpr size_t kTotal = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT;
    for (size_t i = 0; i < kTotal; ++i) {
      buf[i] = (buf[i] & 0xF7DE) >> 1;
    }
  }
  canvas_.fillRoundRect(16, 86, TFT_WIDTH - 32, 136, 18, kColCard);
  canvas_.drawRoundRect(16, 86, TFT_WIDTH - 32, 136, 18, kColSky);
  canvas_.drawRoundRect(17, 87, TFT_WIDTH - 34, 134, 17, kColCardBorder);
  drawUtf8Centered(headline != nullptr ? headline : "Espune", TFT_WIDTH / 2, 126, kColSunny);
  if (line1 != nullptr) drawUtf8Clipped(line1, 28, 162, TFT_WIDTH - 56, kColTextMain);
  if (line2 != nullptr) drawUtf8Centered(line2, TFT_WIDTH / 2, 192, kColTextSoft);
  finishFrame(t0);
}

void PlayerUI::renderHome(uint8_t cursor, const PlayerSnapshot& snap,
                          const SdMusicLibrary& lib, const WifiTransferView& wifiView,
                          const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  // Top-left live status pill (y = 9..33, symmetrical with top-right volume pill)
  // Shows live Wi-Fi IP when online, or TF capacity + active DSP preset when offline
  const bool staOn = (wifiView.mode == WifiTransferMode::StaReady && wifiView.ip[0] != '\0');
  const bool apOn = (wifiView.mode == WifiTransferMode::ApReady && wifiView.ip[0] != '\0');
  const uint16_t leftBorder = staOn ? kColMint : (apOn ? kColSunny : kColCardBorder);
  canvas_.fillRoundRect(12 + slideX, 9, 128, 24, 12, kColCard);
  canvas_.drawRoundRect(12 + slideX, 9, 128, 24, 12, leftBorder);

  if (staOn || apOn) {
    // Minimalist Wi-Fi signal icon (cx = 24, cy = 24)
    const uint16_t wCol = staOn ? kColMint : kColSunny;
    const int16_t wx = 24 + slideX;
    const int16_t wy = 24;
    canvas_.fillCircle(wx, wy, 1, wCol);
    canvas_.drawFastHLine(wx - 2, wy - 3, 5, wCol);
    canvas_.drawFastHLine(wx - 4, wy - 6, 9, wCol);
    canvas_.drawPixel(wx - 3, wy - 2, wCol);
    canvas_.drawPixel(wx + 3, wy - 2, wCol);
    canvas_.drawPixel(wx - 5, wy - 5, wCol);
    canvas_.drawPixel(wx + 5, wy - 5, wCol);

    char ipTxt[36];
    if (staOn) {
      snprintf(ipTxt, sizeof(ipTxt), "%s", wifiView.ip);
    } else {
      snprintf(ipTxt, sizeof(ipTxt), "AP %s", wifiView.ip);
    }
    canvas_.setTextSize(1);
    canvas_.setTextColor(staOn ? kColMint : kColSunny);
    canvas_.setCursor(34 + slideX, 17);
    canvas_.print(ipTxt);
  } else {
    // Wi-Fi off: show TF used / total capacity (e.g. 12G / 117G)
    canvas_.fillCircle(23 + slideX, 21, 3, lib.isMounted() ? kColSky : kColCoral);
    char infoTxt[48];
    if (lib.isMounted()) {
      const uint64_t totalG = lib.cardSizeMB() / 1024ULL;
      if (lib.hasUsedSize()) {
        const uint64_t usedM = lib.usedSizeMB();
        if (usedM >= 10240ULL) {
          snprintf(infoTxt, sizeof(infoTxt), "TF %lluG / %lluG",
                   static_cast<unsigned long long>(usedM / 1024ULL),
                   static_cast<unsigned long long>(totalG));
        } else if (usedM >= 1024ULL) {
          snprintf(infoTxt, sizeof(infoTxt), "TF %.1fG / %lluG",
                   static_cast<double>(usedM) / 1024.0,
                   static_cast<unsigned long long>(totalG));
        } else {
          snprintf(infoTxt, sizeof(infoTxt), "TF %lluM / %lluG",
                   static_cast<unsigned long long>(usedM),
                   static_cast<unsigned long long>(totalG));
        }
      } else {
        snprintf(infoTxt, sizeof(infoTxt), "TF %lluG",
                 static_cast<unsigned long long>(totalG));
      }
    } else {
      snprintf(infoTxt, sizeof(infoTxt), "NO TF CARD");
    }
    canvas_.setTextSize(1);
    canvas_.setTextColor(kColTextSoft);
    canvas_.setCursor(32 + slideX, 17);
    canvas_.print(infoTxt);
  }

  // Top-right volume + live mini-EQ pill
  const bool playing = (snap.status == PlaybackStatus::Playing && snap.trackCount > 0);
  canvas_.fillRoundRect(164 + slideX, 9, 64, 24, 12, kColCard);
  canvas_.drawRoundRect(164 + slideX, 9, 64, 24, 12, playing ? kColSky : kColCardBorder);
  drawMiniEq(172 + slideX, 14, playing, playing ? kColSky : kColTextMuted);
  char volTxt[8];
  snprintf(volTxt, sizeof(volTxt), "%u%%", static_cast<unsigned>(snap.volumePct));
  canvas_.setTextSize(1);
  canvas_.setTextColor(kColTextMain);
  canvas_.setCursor(194 + slideX, 17);
  canvas_.print(volTxt);

  constexpr int16_t kListTop = 44;
  constexpr int16_t kRowH = 48;
  constexpr int16_t kCardH = 42;

  homeCursorSpring_.setTarget(static_cast<float>(kListTop + cursor * kRowH));
  homeCursorSpring_.step(dt);

  // Draw unselected solid cartoon cards first (blazing fast, zero alpha reads!)
  for (uint8_t i = 0; i < 5; ++i) {
    if (i == cursor) continue;
    const int16_t y = kListTop + i * kRowH;
    canvas_.fillRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 13, kColCard);
    canvas_.drawRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 13, kColCardBorder);
  }

  // Draw Q-bounce sky-blue cartoon jelly capsule on top
  drawJellyPill(12 + slideX,
                static_cast<int16_t>(lroundf(homeCursorSpring_.value)),
                TFT_WIDTH - 24, kCardH, 13, kColSky, homeCursorSpring_.velocity);

  const char* titles[5] = {"正在播放", "音乐库", "音效空间", "循环模式", "系统设置"};
  char subs[5][44];
  snprintf(subs[0], sizeof(subs[0]), "%s",
           (snap.trackCount > 0 && snap.trackTitle != nullptr) ? snap.trackTitle : "暂未播放歌曲");
  snprintf(subs[1], sizeof(subs[1]), "%s",
           lib.isMounted() ? "浏览 TF 卡全部音乐" : "未检测到 TF 卡");
  snprintf(subs[2], sizeof(subs[2]), "当前: %s", audioEffectNameZh(snap.effect));
  snprintf(subs[3], sizeof(subs[3]), "当前: %s", playModeLabel(snap.playMode));
  snprintf(subs[4], sizeof(subs[4]), "%s %s", ESPUNE_DEVICE_NAME, ESPUNE_FW_VERSION);

  for (uint8_t i = 0; i < 5; ++i) {
    const int16_t y = kListTop + i * kRowH;
    const bool sel = (i == cursor);
    drawHomeItemIcon(i, 36 + slideX, y + kCardH / 2, sel ? kColIce : kColSky);
    drawUtf8Clipped(titles[i], 56 + slideX, y + 19, 144, sel ? kColTextMain : kColTextSoft);
    drawUtf8Clipped(subs[i], 56 + slideX, y + 36, 150, sel ? kColIce : kColTextMuted);

    const uint16_t chevCol = sel ? kColSunny : kColCardBorder;
    const int16_t cx = TFT_WIDTH - 24 + slideX;
    const int16_t cy = y + kCardH / 2;
    canvas_.drawLine(cx - 3, cy - 4, cx + 1, cy, chevCol);
    canvas_.drawLine(cx + 1, cy, cx - 3, cy + 4, chevCol);
  }

  canvas_.fillRoundRect(14, 292, TFT_WIDTH - 28, 22, 11, kColCard);
  canvas_.drawRoundRect(14, 292, TFT_WIDTH - 28, 22, 11, kColCardBorder);
  drawUtf8Centered("拧选 · 短按进 · 长按退", TFT_WIDTH / 2, 308, kColTextSoft);

  finishFrame(t0, dt);
}

void PlayerUI::renderBrowser(const char* currentDir, const SdBrowserItem* items,
                             uint16_t count, uint16_t cursor, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  const char* dirLabel = (currentDir != nullptr && strcmp(currentDir, "/") != 0)
                             ? (strrchr(currentDir, '/') ? strrchr(currentDir, '/') + 1 : currentDir)
                             : "音乐库";
  drawUtf8Clipped(dirLabel, 16 + slideX, 27, 134, kColTextMain);

  char cntBuf[16];
  snprintf(cntBuf, sizeof(cntBuf), "%u/%u",
           count > 0 ? static_cast<unsigned>(cursor + 1U) : 0U,
           static_cast<unsigned>(count));
  canvas_.fillRoundRect(172 + slideX, 10, 56, 20, 10, kColCard);
  canvas_.drawRoundRect(172 + slideX, 10, 56, 20, 10, kColSky);
  canvas_.setTextSize(1);
  canvas_.setTextColor(kColIce);
  canvas_.setCursor(182 + slideX, 16);
  canvas_.print(cntBuf);

  if (count == 0 || items == nullptr) {
    canvas_.fillRoundRect(20, 110, TFT_WIDTH - 40, 80, 16, kColCard);
    canvas_.drawRoundRect(20, 110, TFT_WIDTH - 40, 80, 16, kColSky);
    drawUtf8Centered("此目录暂无支持歌曲", TFT_WIDTH / 2, 148, kColTextMain);
    drawUtf8Centered("长按旋钮返回上一级", TFT_WIDTH / 2, 174, kColTextSoft);
    finishFrame(t0, dt);
    return;
  }

  constexpr int16_t kListTop = 40;
  constexpr int16_t kRowH = 44;
  constexpr int16_t kCardH = 38;
  constexpr int16_t kVisibleRows = 6;

  float targetScroll = browserScrollSpring_.target;
  const float maxScroll = (count > kVisibleRows)
                              ? static_cast<float>((count - kVisibleRows) * kRowH)
                              : 0.0f;
  const float cursorRowY = static_cast<float>(cursor * kRowH);
  if (cursorRowY < targetScroll) {
    targetScroll = cursorRowY;
  } else if (cursorRowY > targetScroll + static_cast<float>((kVisibleRows - 1) * kRowH)) {
    targetScroll = cursorRowY - static_cast<float>((kVisibleRows - 1) * kRowH);
  }
  if (targetScroll < 0.0f) targetScroll = 0.0f;
  if (targetScroll > maxScroll) targetScroll = maxScroll;

  const String dirStr(currentDir != nullptr ? currentDir : "/");
  if (lastBrowserDir_ != dirStr || lastBrowserCount_ != count) {
    lastBrowserDir_ = dirStr;
    lastBrowserCount_ = count;
    browserScrollSpring_.snap(targetScroll);
    browserCursorSpring_.snap(cursorRowY - targetScroll);
  } else {
    // If wrapping across a long list (> 3 rows jump), start spring near destination so it never flies off-screen
    if (fabsf(targetScroll - browserScrollSpring_.value) > static_cast<float>(kRowH * 3)) {
      const float dir = (targetScroll > browserScrollSpring_.value) ? -1.0f : 1.0f;
      browserScrollSpring_.snap(targetScroll + dir * static_cast<float>(kRowH));
    }
    browserScrollSpring_.setTarget(targetScroll);
    browserScrollSpring_.step(dt);
    // Always target cursor position relative to targetScroll so pill NEVER escapes [0 .. (kVisibleRows-1)*kRowH]
    browserCursorSpring_.setTarget(cursorRowY - targetScroll);
    browserCursorSpring_.step(dt);
  }

  constexpr int16_t kMaxPillOffset = (kVisibleRows - 1) * kRowH;
  float clampedPillOff = browserCursorSpring_.value;
  if (clampedPillOff < 0.0f) clampedPillOff = 0.0f;
  if (clampedPillOff > static_cast<float>(kMaxPillOffset)) clampedPillOff = static_cast<float>(kMaxPillOffset);

  const int32_t firstIdx = static_cast<int32_t>(floorf(browserScrollSpring_.value / kRowH));
  const int32_t startIdx = (firstIdx > 0) ? (firstIdx - 1) : 0;
  const int32_t endIdx = (firstIdx + kVisibleRows < static_cast<int32_t>(count))
                             ? (firstIdx + kVisibleRows)
                             : static_cast<int32_t>(count - 1);

  // Draw unselected cartoon cards strictly inside viewport [kListTop .. TFT_HEIGHT - 6]
  for (int32_t i = startIdx; i <= endIdx; ++i) {
    if (static_cast<uint16_t>(i) == cursor) continue;
    const int16_t y = kListTop + static_cast<int16_t>(lroundf(static_cast<float>(i * kRowH) - browserScrollSpring_.value));
    if (y < kListTop || (y + kCardH) > (TFT_HEIGHT - 4)) continue;
    canvas_.fillRoundRect(10 + slideX, y, TFT_WIDTH - 26, kCardH, 12, kColCard);
    canvas_.drawRoundRect(10 + slideX, y, TFT_WIDTH - 26, kCardH, 12, kColCardBorder);
  }

  // Draw jelly highlight capsule strictly clamped inside viewport
  const int16_t pillY = kListTop + static_cast<int16_t>(lroundf(clampedPillOff));
  drawJellyPill(10 + slideX, pillY, TFT_WIDTH - 26, kCardH, 12,
                kColSky, browserCursorSpring_.velocity);

  // Draw icons, titles, and codec badges strictly inside viewport
  for (int32_t i = startIdx; i <= endIdx; ++i) {
    const int16_t y = kListTop + static_cast<int16_t>(lroundf(static_cast<float>(i * kRowH) - browserScrollSpring_.value));
    if (y < kListTop || (y + kCardH) > (TFT_HEIGHT - 4)) continue;

    const SdBrowserItem& item = items[i];
    const bool sel = (static_cast<uint16_t>(i) == cursor);

    if (item.isParent) {
      drawUpIcon(22 + slideX, y + 11, sel ? kColIce : kColSky);
    } else if (item.isDir) {
      drawFolderIcon(22 + slideX, y + 11, sel ? kColSunny : kColSky);
    } else {
      drawMusicIcon(22 + slideX, y + 11, sel ? kColIce : kColSky);
    }

    const int16_t textMaxW = item.isDir ? 166 : 120;
    drawUtf8Clipped(item.displayName != nullptr ? item.displayName : "?",
                    46 + slideX, y + 25, textMaxW,
                    sel ? kColTextMain : kColTextSoft);

    if (!item.isDir && !item.isParent) {
      drawCodecBadge(TFT_WIDTH - 58 + slideX, y + 11, item.codec);
    }
  }

  if (count > kVisibleRows) {
    const int16_t trackTop = kListTop + 4;
    const int16_t trackH = kVisibleRows * kRowH - 12;
    canvas_.fillRoundRect(TFT_WIDTH - 8, trackTop, 4, trackH, 2, kColCard);
    int16_t thumbH = static_cast<int16_t>((static_cast<int32_t>(trackH) * kVisibleRows) / count);
    if (thumbH < 22) thumbH = 22;
    const float frac = (maxScroll > 0.0f) ? (browserScrollSpring_.value / maxScroll) : 0.0f;
    const int16_t thumbY = trackTop + static_cast<int16_t>(frac * (trackH - thumbH));
    canvas_.fillRoundRect(TFT_WIDTH - 9, thumbY, 6, thumbH, 3, kColSky);
  }

  finishFrame(t0, dt);
}

void PlayerUI::renderPlayer(const PlayerSnapshot& snap, AudioCodecType codec,
                            const LrcLyrics* lyrics, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  const uint32_t now = millis();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);
  coverBounceSpring_.step(dt);

  // Dynamic theme colors extracted from album cover (smoothly interpolated via springs)
  const uint16_t theme = PsramCanvas16::rgb565(
      static_cast<uint8_t>(constrain(static_cast<int>(accentRSpring_.value), 0, 255)),
      static_cast<uint8_t>(constrain(static_cast<int>(accentGSpring_.value), 0, 255)),
      static_cast<uint8_t>(constrain(static_cast<int>(accentBSpring_.value), 0, 255)));
  const uint16_t themeLight = PsramCanvas16::blend565(theme, kColTextMain, 120);
  const uint16_t themeDark = PsramCanvas16::blend565(kColBgDeep, theme, 82);

  // Full-screen album poster with adjustable black translucent mask
  blitBackground(cover, false);

  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));
  const int16_t bounceY = static_cast<int16_t>(lroundf(coverBounceSpring_.value * 0.16f));

  // Top bar
  drawCodecBadge(14 + slideX, 10, codec);

  const char* fxTag = effectShortTag(snap.effect);
  const int16_t fxW = static_cast<int16_t>(strlen(fxTag) * 6 + 12);
  const int16_t fxX = 64 + slideX;
  canvas_.fillRoundRect(fxX, 10, fxW, 15, 7, kColBgDeep);
  canvas_.drawRoundRect(fxX, 10, fxW, 15, 7,
                        snap.effect == AudioEffect::Original ? kColCardBorder : theme);
  canvas_.setTextSize(1);
  canvas_.setTextColor(snap.effect == AudioEffect::Original ? kColTextSoft : themeLight);
  canvas_.setCursor(fxX + 6, 14);
  canvas_.print(fxTag);

  char idxBuf[16];
  snprintf(idxBuf, sizeof(idxBuf), "%u/%u",
           snap.trackCount > 0 ? static_cast<unsigned>(snap.trackIndex + 1U) : 0U,
           static_cast<unsigned>(snap.trackCount));
  canvas_.setTextSize(1);
  canvas_.setTextColor(kColTextSoft);
  canvas_.setCursor(TFT_WIDTH - 46 + slideX, 14);
  canvas_.print(idxBuf);

  // Song Title floating over poster
  const char* title = (snap.trackTitle != nullptr && snap.trackTitle[0] != '\0')
                          ? snap.trackTitle
                          : "未选择歌曲";
  drawUtf8Marquee(title, 14 + slideX, 48 + bounceY, TFT_WIDTH - 28, kColTextMain, now);

  // Dynamic theme underline under title
  canvas_.fillRoundRect(78 + slideX, 56 + bounceY, 54, 3, 1, theme);
  canvas_.fillRoundRect(136 + slideX, 56 + bounceY, 26, 3, 1, themeLight);

  // 5-Line Floating Synced Lyrics Stage (y = 68..248)
  const bool hasLrc = (lyrics != nullptr && lyrics->hasLyrics());
  if (hasLrc) {
    const int32_t curIdx = lyrics->findActiveLine(snap.positionMs);
    constexpr float kLineSpacing = 32.0f;
    if (lastLyricsPtr_ != lyrics) {
      lastLyricsPtr_ = lyrics;
      lastLyricIdx_ = curIdx;
      lyricScrollSpring_.snap(static_cast<float>((curIdx >= 0 ? curIdx : 0) * kLineSpacing));
    } else if (curIdx != lastLyricIdx_) {
      lastLyricIdx_ = curIdx;
      lyricScrollSpring_.setTarget(static_cast<float>((curIdx >= 0 ? curIdx : 0) * kLineSpacing));
    }
    lyricScrollSpring_.step(dt);

    // Dynamic-tinted translucent pill behind active center lyric line
    canvas_.fillAlphaRoundRect(10 + slideX, 142, TFT_WIDTH - 20, 30, 14, themeDark, 150);
    canvas_.drawRoundRect(10 + slideX, 142, TFT_WIDTH - 20, 30, 14, theme);

    const int32_t baseLine = (curIdx >= 0) ? curIdx : 0;
    for (int32_t offset = -2; offset <= 2; ++offset) {
      const int32_t lineIdx = baseLine + offset;
      const char* lineText = lyrics->lineText(lineIdx);
      if (lineText == nullptr || lineText[0] == '\0') continue;

      const float yFloat = 162.0f + (static_cast<float>(lineIdx) * kLineSpacing - lyricScrollSpring_.value);
      const int16_t baselineY = static_cast<int16_t>(lroundf(yFloat));
      if (baselineY < 78 || baselineY > 246) continue;

      const int32_t dist = abs(lineIdx - curIdx);
      const uint16_t col = (dist == 0) ? kColTextMain : ((dist == 1) ? kColTextSoft : kColTextMuted);

      const int16_t w = measureUtf8Width(lineText);
      if (w <= TFT_WIDTH - 28) {
        drawUtf8(lineText, TFT_WIDTH / 2 - w / 2 + slideX, baselineY, col);
      } else if (dist == 0) {
        drawUtf8Marquee(lineText, 16 + slideX, baselineY, TFT_WIDTH - 32, col, now);
      } else {
        drawUtf8Clipped(lineText, 16 + slideX, baselineY, TFT_WIDTH - 32, col);
      }
    }
  } else {
    // No LRC: let the full-screen album poster shine, with a clean compact HiFi spec & mode pill
    canvas_.fillAlphaRoundRect(20 + slideX, 194 + bounceY, TFT_WIDTH - 40, 48, 14, themeDark, 145);
    canvas_.drawRoundRect(20 + slideX, 194 + bounceY, TFT_WIDTH - 40, 48, 14, theme);

    char specBuf[44];
    snprintf(specBuf, sizeof(specBuf), "%.1f kHz  ·  %lu kbps",
             static_cast<double>(snap.sampleRate) / 1000.0,
             static_cast<unsigned long>(snap.bitrate / 1000U));
    drawUtf8Centered(specBuf, TFT_WIDTH / 2 + slideX, 214 + bounceY, kColTextMain);

    char subBuf[48];
    snprintf(subBuf, sizeof(subBuf), "%s  ·  %s",
             audioEffectNameZh(snap.effect), playModeLabel(snap.playMode));
    drawUtf8Centered(subBuf, TFT_WIDTH / 2 + slideX, 234 + bounceY, themeLight);
  }

  // Bottom Dynamic-Themed Cartoon Progress Bar (y = 259)
  const int16_t barX = 16 + slideX;
  const int16_t barY = 259;
  const int16_t barW = TFT_WIDTH - 32;
  const int16_t barH = 8;
  canvas_.fillRoundRect(barX, barY, barW, barH, 4, themeDark);

  int16_t fillW = 0;
  if (snap.durationMs > 0) {
    uint32_t clamped = (snap.positionMs > snap.durationMs) ? snap.durationMs : snap.positionMs;
    fillW = static_cast<int16_t>((static_cast<uint64_t>(barW) * clamped) / snap.durationMs);
  }
  if (fillW > 0) {
    canvas_.fillRoundRect(barX, barY, fillW < 8 ? 8 : fillW, barH, 4, theme);
    if (fillW > 12) {
      canvas_.drawFastHLine(barX + 4, barY + 1, fillW - 8, themeLight);
    }
  }
  // Chunky cartoon round thumb with dynamic theme core
  const int16_t knobX = barX + ((fillW > barW) ? barW : fillW);
  canvas_.fillCircle(knobX, barY + 4, 6, kColTextMain);
  canvas_.fillCircle(knobX, barY + 4, 3, theme);

  // Bottom row: Left playback time | Center Play/Pause pill | Right live volume (symmetrical, borderless)
  char posStr[6];
  formatTime(snap.positionMs / 1000U, posStr);

  canvas_.setTextSize(1);
  canvas_.setTextColor(kColTextSoft);
  canvas_.setCursor(16 + slideX, 282);
  canvas_.print(posStr);

  const bool isPlaying = (snap.status == PlaybackStatus::Playing);
  const int16_t pillX = (TFT_WIDTH - 84) / 2 + slideX;  // Exact center: 78..162
  canvas_.fillRoundRect(pillX, 274, 84, 24, 12, themeDark);
  canvas_.drawRoundRect(pillX, 274, 84, 24, 12, isPlaying ? theme : kColCardBorder);
  if (isPlaying) {
    canvas_.fillTriangle(pillX + 14, 281, pillX + 14, 291, pillX + 22, 286, themeLight);
    drawUtf8("播放中", pillX + 28, 292, kColTextMain);
  } else {
    canvas_.fillRect(pillX + 14, 281, 3, 10, themeLight);
    canvas_.fillRect(pillX + 19, 281, 3, 10, themeLight);
    drawUtf8("已暂停", pillX + 28, 292, kColTextSoft);
  }

  // Right-aligned live volume (no enclosing box/pill, symmetrical with left timestamp)
  {
    char volStr[8];
    snprintf(volStr, sizeof(volStr), "%u%%", static_cast<unsigned>(snap.volumePct));
    const int16_t textW = static_cast<int16_t>(strlen(volStr) * 6U);
    const int16_t iconW = 13;
    const int16_t vx = (TFT_WIDTH - 16) - (iconW + textW) + slideX;
    const uint16_t spkCol = (snap.volumePct == 0) ? kColTextMuted : themeLight;
    // Minimalist speaker icon vertically centered at y = 285
    canvas_.fillRect(vx, 284, 3, 4, spkCol);
    canvas_.fillTriangle(vx + 3, 284, vx + 7, 281, vx + 7, 290, spkCol);
    if (snap.volumePct > 0) {
      canvas_.drawFastVLine(vx + 9, 284, 4, theme);
    }
    canvas_.setTextSize(1);
    canvas_.setTextColor(kColTextSoft);
    canvas_.setCursor(vx + iconW, 282);
    canvas_.print(volStr);
  }

  canvas_.setTextSize(1);
  canvas_.setTextColor(kColTextMuted);
  canvas_.setCursor(28 + slideX, 306);
  canvas_.print("HOLD+TURN:SEEK   HOLD:MENU");

  finishFrame(t0, dt);
}

void PlayerUI::renderEffects(uint8_t cursor, AudioEffect activeEffect, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  drawUtf8("音效空间", 16 + slideX, 27, kColTextMain);
  canvas_.fillRoundRect(144 + slideX, 8, 84, 24, 12, kColCard);
  canvas_.drawRoundRect(144 + slideX, 8, 84, 24, 12, kColSky);
  drawUtf8Centered("实时生效", 186 + slideX, 26, kColIce);

  constexpr int16_t kListTop = 48;
  constexpr int16_t kRowH = 60;
  constexpr int16_t kCardH = 52;
  constexpr uint8_t kCount = static_cast<uint8_t>(AudioEffect::Count);

  effectsCursorSpring_.setTarget(static_cast<float>(kListTop + cursor * kRowH));
  effectsCursorSpring_.step(dt);

  for (uint8_t i = 0; i < kCount; ++i) {
    if (i == cursor) continue;
    const int16_t y = kListTop + i * kRowH;
    canvas_.fillRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCard);
    canvas_.drawRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCardBorder);
  }

  drawJellyPill(12 + slideX,
                static_cast<int16_t>(lroundf(effectsCursorSpring_.value)),
                TFT_WIDTH - 24, kCardH, 12, kColSky, effectsCursorSpring_.velocity);

  for (uint8_t i = 0; i < kCount; ++i) {
    const AudioEffect fx = static_cast<AudioEffect>(i);
    const int16_t y = kListTop + i * kRowH;
    const bool sel = (i == cursor);
    const bool active = (fx == activeEffect);

    drawUtf8Clipped(audioEffectNameZh(fx), 24 + slideX, y + 21, 150,
                    sel ? kColTextMain : kColTextSoft);
    drawUtf8Clipped(effectDescription(fx), 24 + slideX, y + 40, 180,
                    sel ? kColIce : kColTextMuted);

    if (active) {
      canvas_.fillCircle(TFT_WIDTH - 26 + slideX, y + kCardH / 2, 6, kColSunny);
      canvas_.fillCircle(TFT_WIDTH - 26 + slideX, y + kCardH / 2, 2, kColBgDeep);
    }
  }

  finishFrame(t0, dt);
}

void PlayerUI::renderSystemInfo(uint8_t cursor, const SystemInfoView& info,
                                const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  drawUtf8("系统设置", 16 + slideX, 27, kColTextMain);

  // Compact Device Info & Storage Overview Card (y = 34..88)
  canvas_.fillRoundRect(14 + slideX, 34, TFT_WIDTH - 28, 54, 13, kColCard);
  canvas_.drawRoundRect(14 + slideX, 34, TFT_WIDTH - 28, 54, 13, kColCardBorder);

  char devLine[44];
  snprintf(devLine, sizeof(devLine), "设备: %s  ·  %s", ESPUNE_DEVICE_NAME, ESPUNE_FW_VERSION);
  drawUtf8Clipped(devLine, 24 + slideX, 54, 192, kColIce);

  char hwLine[48];
  if (info.sdMounted) {
    snprintf(hwLine, sizeof(hwLine), "TF %lluGB · PSRAM %luMB",
             static_cast<unsigned long long>(info.cardSizeMB / 1024ULL),
             static_cast<unsigned long>(info.psramTotalMB));
  } else {
    snprintf(hwLine, sizeof(hwLine), "TF 未挂载 · PSRAM %luMB",
             static_cast<unsigned long>(info.psramTotalMB));
  }
  drawUtf8Clipped(hwLine, 24 + slideX, 78, 192, kColMint);

  // 5 Interactive Setting Pills (y = 94, 132, 170, 208, 246)
  constexpr int16_t kOptTop = 94;
  constexpr int16_t kOptStep = 38;
  constexpr int16_t kOptH = 33;

  sysCursorSpring_.setTarget(static_cast<float>(kOptTop + cursor * kOptStep));
  sysCursorSpring_.step(dt);

  for (uint8_t i = 0; i < 5; ++i) {
    if (i == cursor) continue;
    const int16_t y = kOptTop + i * kOptStep;
    canvas_.fillRoundRect(14 + slideX, y, TFT_WIDTH - 28, kOptH, 11, kColCard);
    canvas_.drawRoundRect(14 + slideX, y, TFT_WIDTH - 28, kOptH, 11, kColCardBorder);
  }

  drawJellyPill(14 + slideX,
                static_cast<int16_t>(lroundf(sysCursorSpring_.value)),
                TFT_WIDTH - 28, kOptH, 11, kColSky, sysCursorSpring_.velocity);

  char brightLabel[36];
  snprintf(brightLabel, sizeof(brightLabel), "屏幕亮度: %u%%",
           static_cast<unsigned>(userBrightnessPct_));
  drawUtf8Centered(brightLabel, TFT_WIDTH / 2 + slideX, kOptTop + 17,
                   cursor == 0 ? kColTextMain : kColTextSoft);
  {
    const int16_t sx = 30 + slideX;
    const int16_t sy = kOptTop + 25;
    const int16_t sw = TFT_WIDTH - 60;
    canvas_.fillRoundRect(sx, sy, sw, 4, 2, kColBgDeep);
    const int16_t fw = static_cast<int16_t>((static_cast<uint32_t>(sw) * userBrightnessPct_) / 100U);
    if (fw > 0) canvas_.fillRoundRect(sx, sy, fw < 4 ? 4 : fw, 4, 2, cursor == 0 ? kColSunny : kColSky);
  }

  char maskLabel[40];
  snprintf(maskLabel, sizeof(maskLabel), "海报遮罩浓度: %u%%",
           static_cast<unsigned>(maskOpacityPct()));
  drawUtf8Centered(maskLabel, TFT_WIDTH / 2 + slideX, kOptTop + kOptStep + 17,
                   cursor == 1 ? kColTextMain : kColTextSoft);
  {
    const int16_t sx = 30 + slideX;
    const int16_t sy = kOptTop + kOptStep + 25;
    const int16_t sw = TFT_WIDTH - 60;
    canvas_.fillRoundRect(sx, sy, sw, 4, 2, kColBgDeep);
    const int16_t fw = static_cast<int16_t>((static_cast<uint32_t>(sw) * maskOpacityPct()) / 100U);
    if (fw > 0) canvas_.fillRoundRect(sx, sy, fw < 4 ? 4 : fw, 4, 2, cursor == 1 ? kColSunny : kColSky);
  }

  char bleLabel[44];
  if (info.bleEnabled) {
    snprintf(bleLabel, sizeof(bleLabel), "蓝牙管理: 开 (%u连/%u记)",
             static_cast<unsigned>(info.bleConnectedCount),
             static_cast<unsigned>(info.bleTrustedCount));
  } else {
    snprintf(bleLabel, sizeof(bleLabel), "蓝牙管理: 已关闭 (省电)");
  }
  drawUtf8Centered(bleLabel, TFT_WIDTH / 2 + slideX, kOptTop + 2 * kOptStep + 22,
                   cursor == 2 ? kColTextMain : kColTextSoft);

  char wifiLabel[44];
  if (info.wifiEnabled) {
    snprintf(wifiLabel, sizeof(wifiLabel), "Wi-Fi 管理: 已开启");
  } else {
    snprintf(wifiLabel, sizeof(wifiLabel), "Wi-Fi 管理: 已关闭 (%u已存)",
             static_cast<unsigned>(info.wifiSavedCount));
  }
  drawUtf8Centered(wifiLabel, TFT_WIDTH / 2 + slideX, kOptTop + 3 * kOptStep + 22,
                   cursor == 3 ? kColTextMain : kColTextSoft);

  drawUtf8Centered("重新挂载并扫描 TF 卡", TFT_WIDTH / 2 + slideX, kOptTop + 4 * kOptStep + 22,
                   cursor == 4 ? kColTextMain : kColTextSoft);

  canvas_.fillRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCard);
  canvas_.drawRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCardBorder);
  drawUtf8Centered("拧选 · 按住+拧调值", TFT_WIDTH / 2, 302, kColTextSoft);

  finishFrame(t0, dt);
}

void PlayerUI::renderBleDevices(uint8_t cursor, bool bleEnabled, const BleDeviceView* devices,
                                uint8_t count, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  drawUtf8("蓝牙设备管理", 16 + slideX, 27, kColTextMain);

  // Row 0 is always the Bluetooth Power Switch; rows 1..showDevs are trusted/connected devices
  const uint8_t showDevs = (count > 4U) ? 4U : count;
  const uint8_t totalRows = static_cast<uint8_t>(1U + showDevs);

  constexpr int16_t kListTop = 44;
  constexpr int16_t kRowH = 46;
  constexpr int16_t kCardH = 40;

  effectsCursorSpring_.setTarget(static_cast<float>(kListTop + (cursor % totalRows) * kRowH));
  effectsCursorSpring_.step(dt);

  for (uint8_t i = 0; i < totalRows; ++i) {
    if (i == cursor) continue;
    const int16_t y = kListTop + i * kRowH;
    canvas_.fillRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCard);
    canvas_.drawRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCardBorder);
  }

  drawJellyPill(12 + slideX,
                static_cast<int16_t>(lroundf(effectsCursorSpring_.value)),
                TFT_WIDTH - 24, kCardH, 12, kColSky, effectsCursorSpring_.velocity);

  // Row 0: Bluetooth radio switch
  {
    const bool sel = (cursor == 0);
    const int16_t y = kListTop;
    canvas_.fillCircle(26 + slideX, y + kCardH / 2, 5, bleEnabled ? kColMint : kColTextDim);
    drawUtf8(bleEnabled ? "蓝牙开关: 已开启" : "蓝牙开关: 已关闭 (省电)",
             38 + slideX, y + 26, sel ? kColTextMain : kColTextSoft);
  }

  // Rows 1..showDevs: Trusted / connected devices (with device name + MAC tail)
  for (uint8_t d = 0; d < showDevs; ++d) {
    const uint8_t rowIdx = static_cast<uint8_t>(d + 1U);
    const int16_t y = kListTop + rowIdx * kRowH;
    const bool sel = (cursor == rowIdx);
    const bool online = devices[d].connected;
    const bool hasName = (devices[d].name[0] != '\0');

    canvas_.fillCircle(26 + slideX, y + kCardH / 2, 4, online ? kColMint : kColTextDim);

    if (hasName) {
      drawUtf8Clipped(devices[d].name, 38 + slideX, y + 18, 178,
                      sel ? kColTextMain : kColTextSoft);
      // Show last 5 chars of MAC (e.g. 7A:63) to disambiguate similar devices
      const size_t addrLen = strlen(devices[d].addr);
      const char* tail = (addrLen >= 5U) ? (devices[d].addr + addrLen - 5U) : devices[d].addr;
      char subBuf[40];
      snprintf(subBuf, sizeof(subBuf), "%s · %s · 短按删",
               online ? "在线" : "已记住", tail);
      drawUtf8Clipped(subBuf, 38 + slideX, y + 35, 178,
                      online ? kColMint : (sel ? kColSunny : kColTextMuted));
    } else {
      canvas_.setTextSize(1);
      canvas_.setTextColor(sel ? kColTextMain : kColTextSoft);
      canvas_.setCursor(38 + slideX, y + 10);
      canvas_.print(devices[d].addr);

      drawUtf8(online ? "在线 · 短按删除" : "已记住 · 短按删除",
               38 + slideX, y + 34, sel ? kColSunny : kColTextMuted);
    }
  }

  if (showDevs == 0) {
    drawUtf8Centered(bleEnabled ? "暂无已授权设备 · 广播中" : "关闭蓝牙可显著降低功耗",
                     TFT_WIDTH / 2 + slideX, 148, kColTextMuted);
  }

  canvas_.fillRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCard);
  canvas_.drawRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCardBorder);
  drawUtf8Centered("短按切换/删除 · 长按返回", TFT_WIDTH / 2, 302, kColTextSoft);

  finishFrame(t0, dt);
}

void PlayerUI::renderWifiManage(uint8_t cursor, bool wifiEnabled, const WifiTransferView& wifiView,
                                const WifiSavedView* wifis, uint8_t count, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);
  pageSlideSpring_.step(dt);

  blitBackground(cover, true);
  const int16_t slideX = static_cast<int16_t>(lroundf(pageSlideSpring_.value));

  drawUtf8("Wi-Fi 管理", 16 + slideX, 27, kColTextMain);

  const uint8_t showNets = (count > 3U) ? 3U : count;
  const uint8_t totalRows = static_cast<uint8_t>(2U + showNets);

  constexpr int16_t kListTop = 44;
  constexpr int16_t kRowH = 46;
  constexpr int16_t kCardH = 40;

  effectsCursorSpring_.setTarget(static_cast<float>(kListTop + (cursor % totalRows) * kRowH));
  effectsCursorSpring_.step(dt);

  for (uint8_t i = 0; i < totalRows; ++i) {
    if (i == cursor) continue;
    const int16_t y = kListTop + i * kRowH;
    canvas_.fillRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCard);
    canvas_.drawRoundRect(12 + slideX, y, TFT_WIDTH - 24, kCardH, 12, kColCardBorder);
  }

  drawJellyPill(12 + slideX,
                static_cast<int16_t>(lroundf(effectsCursorSpring_.value)),
                TFT_WIDTH - 24, kCardH, 12, kColSky, effectsCursorSpring_.velocity);

  const bool staConnected = wifiEnabled && (wifiView.mode == WifiTransferMode::StaReady);
  const bool apRunning = wifiEnabled && (wifiView.mode == WifiTransferMode::ApReady);

  // Row 0: Independent Wi-Fi Power Switch (clean status only, no duplicate IP)
  {
    const bool sel = (cursor == 0);
    const int16_t y = kListTop;
    canvas_.fillCircle(26 + slideX, y + kCardH / 2, 5, wifiEnabled ? kColMint : kColTextDim);
    drawUtf8(wifiEnabled ? "Wi-Fi 开关: 已开启" : "Wi-Fi 开关: 已关闭 (省电)",
             38 + slideX, y + 26, sel ? kColTextMain : kColTextSoft);
  }

  // Row 1: Explicit AP Hotspot Mode (separated from router Wi-Fi)
  {
    const bool sel = (cursor == 1);
    const int16_t y = kListTop + kRowH;
    canvas_.fillCircle(26 + slideX, y + kCardH / 2, 4, apRunning ? kColSunny : kColTextDim);
    drawUtf8Clipped(apRunning ? "热点 AP: Espune-WiFi (已开)" : "开启热点 AP (配网/直连)",
                    38 + slideX, y + 18, 184, sel ? kColTextMain : kColTextSoft);
    char apSub[44];
    snprintf(apSub, sizeof(apSub), "%s",
             apRunning ? "http://192.168.4.1" : "短按开启热点 · 192.168.4.1");
    drawUtf8Clipped(apSub, 38 + slideX, y + 35, 184,
                    apRunning ? kColSunny : (sel ? kColIce : kColTextMuted));
  }

  // Rows 2..showNets+1: Saved Wi-Fi routers (short press -> Connect / Delete)
  for (uint8_t w = 0; w < showNets; ++w) {
    const uint8_t rowIdx = static_cast<uint8_t>(w + 2U);
    const int16_t y = kListTop + rowIdx * kRowH;
    const bool sel = (cursor == rowIdx);
    const bool isOnline = staConnected && (strcmp(wifiView.ssid, wifis[w].ssid) == 0);

    canvas_.fillCircle(26 + slideX, y + kCardH / 2, 4, isOnline ? kColMint : kColTextDim);
    drawUtf8Clipped(wifis[w].ssid, 38 + slideX, y + 18, 174, sel ? kColTextMain : kColTextSoft);

    char subBuf[48];
    if (isOnline) {
      snprintf(subBuf, sizeof(subBuf), "已连接 %s", wifiView.ip);
    } else {
      snprintf(subBuf, sizeof(subBuf), "已保存 · 短按连接/删");
    }
    drawUtf8Clipped(subBuf, 38 + slideX, y + 35, 174,
                    isOnline ? kColMint : (sel ? kColSunny : kColTextMuted));
  }

  if (showNets == 0) {
    drawUtf8Centered("暂无已保存路由器", TFT_WIDTH / 2 + slideX, 174, kColTextMuted);
    drawUtf8Centered("可通过蓝牙配网或热点网页配网", TFT_WIDTH / 2 + slideX, 198, kColTextMuted);
  }

  canvas_.fillRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCard);
  canvas_.drawRoundRect(14, 286, TFT_WIDTH - 28, 22, 11, kColCardBorder);
  drawUtf8Centered("短按开关/连接 · 长按返回", TFT_WIDTH / 2, 302, kColTextSoft);

  finishFrame(t0, dt);
}

void PlayerUI::renderWifiBusyScreen(const WifiTransferView& view, const CoverArt* cover) {
  if (!canvas_.isReady()) return;
  const uint32_t t0 = micros();
  const float dt = stepTime();
  updateAccentSprings(cover, dt);

  blitBackground(cover, true);

  // Darken full screen cleanly so user immediately sees the device is busy transferring
  uint16_t* buf = canvas_.buffer();
  if (buf != nullptr) {
    constexpr size_t kTotal = static_cast<size_t>(TFT_WIDTH) * TFT_HEIGHT;
    for (size_t i = 0; i < kTotal; ++i) {
      buf[i] = (buf[i] & 0xF7DE) >> 1;
    }
  }

  const bool isUpload = (view.rxKBps > 0 || strncmp(view.activity, "上传", 6) == 0);
  const uint16_t accent = isUpload ? kColSky : kColMint;

  // Centered transfer card
  constexpr int16_t cx = 18;
  constexpr int16_t cy = 58;
  constexpr int16_t cw = TFT_WIDTH - 36;
  constexpr int16_t ch = 204;
  canvas_.fillRoundRect(cx, cy, cw, ch, 20, kColCard);
  canvas_.drawRoundRect(cx, cy, cw, ch, 20, accent);
  canvas_.drawRoundRect(cx + 1, cy + 1, cw - 2, ch - 2, 19, kColCardBorder);

  // Large transfer direction icon badge
  const int16_t ix = TFT_WIDTH / 2;
  const int16_t iy = cy + 36;
  canvas_.fillCircle(ix, iy, 20, kColBgDeep);
  canvas_.drawCircle(ix, iy, 20, accent);
  if (isUpload) {
    // Down arrow ↓ (receiving into ESP32)
    canvas_.fillRect(ix - 2, iy - 10, 5, 13, accent);
    canvas_.fillTriangle(ix - 8, iy + 2, ix + 8, iy + 2, ix, iy + 11, accent);
  } else {
    // Up arrow ↑ (reading from ESP32)
    canvas_.fillRect(ix - 2, iy - 3, 5, 13, accent);
    canvas_.fillTriangle(ix - 8, iy - 2, ix + 8, iy - 2, ix, iy - 11, accent);
  }

  drawUtf8Centered(isUpload ? "Wi-Fi 传歌中..." : "Wi-Fi 读取中...",
                   TFT_WIDTH / 2, cy + 80, kColTextMain);

  // File name / activity
  drawUtf8Clipped(view.activity, cx + 16, cy + 108, cw - 32, kColIce);

  // Live speed readout (KB/s or MB/s)
  const uint16_t kb = isUpload ? view.rxKBps : view.txKBps;
  char spdBuf[28];
  if (kb >= 1024U) {
    snprintf(spdBuf, sizeof(spdBuf), "%.1f MB/s", static_cast<double>(kb) / 1024.0);
  } else if (kb > 0U) {
    snprintf(spdBuf, sizeof(spdBuf), "%u KB/s", static_cast<unsigned>(kb));
  } else {
    snprintf(spdBuf, sizeof(spdBuf), "传输中...");
  }
  drawUtf8Centered(spdBuf, TFT_WIDTH / 2, cy + 136, accent);

  // Progress bar
  constexpr int16_t bx = cx + 18;
  constexpr int16_t by = cy + 152;
  constexpr int16_t bw = cw - 36;
  constexpr int16_t bh = 10;
  canvas_.fillRoundRect(bx, by, bw, bh, 5, kColBgDeep);
  const uint8_t pct = (view.uploadPct > 100U) ? 100U : view.uploadPct;
  const int16_t fw = static_cast<int16_t>((static_cast<uint32_t>(bw) * pct) / 100U);
  if (fw > 0) {
    canvas_.fillRoundRect(bx, by, (fw < 10) ? 10 : fw, bh, 5, accent);
  }

  char pctBuf[16];
  snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(pct));
  canvas_.setTextSize(1);
  canvas_.setTextColor(kColTextSoft);
  const int16_t pw = static_cast<int16_t>(strlen(pctBuf) * 6);
  canvas_.setCursor((TFT_WIDTH - pw) / 2, by + 16);
  canvas_.print(pctBuf);

  drawUtf8Centered("已暂停播放 · 全速传输中", TFT_WIDTH / 2, 294, kColTextMuted);

  // Push directly without top-bar badges or modals
  const uint32_t pushStartUs = micros();
  canvas_.pushToDisplay(display_);
  const uint32_t endUs = micros();
  perfAccumDrawUs_ += (pushStartUs - t0);
  perfAccumPushUs_ += (endUs - pushStartUs);
  ++perfFrames_;
}
