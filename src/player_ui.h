#pragma once

#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <stdint.h>

#include "ble_remote.h"
#include "config.h"
#include "cover_art.h"
#include "lrc_parser.h"
#include "player_state.h"
#include "psram_canvas.h"
#include "sd_library.h"
#include "spring_anim.h"
#include "st7789_dma.h"
#include "wifi_file_server.h"

enum class UiScreen : uint8_t {
  Home = 0,
  Browser,
  Player,
  Effects,
  SystemInfo,
  BleDevices,
  WifiManage,
};

enum class HudKind : uint8_t {
  None = 0,
  Volume,
  Seek,
  Toast,
};

struct SystemInfoView {
  const char* cardType;
  uint64_t cardSizeMB;
  uint32_t sdFreqHz;
  bool sdMounted;
  bool psramActive;
  uint32_t psramTotalMB;
  uint32_t freeHeapKB;
  const char* codecTag;
  uint32_t sampleRate;
  uint32_t bitrate;
  uint8_t bleTrustedCount;
  uint8_t bleConnectedCount;
  bool bleEnabled;
  uint8_t wifiSavedCount;
  bool wifiEnabled;
};

class PlayerUI {
 public:
  PlayerUI();
  ~PlayerUI();

  void begin();
  void onScreenEnter(UiScreen screen, int16_t slideDir = 1);
  void triggerVolumeHud(uint8_t volumePct);
  void triggerSeekHud(int32_t deltaSec, uint32_t targetMs, uint32_t durationMs);
  void triggerToast(const char* text);
  void triggerCoverBounce();
  void cycleMaskOpacity();
  void adjustMaskOpacity(int32_t deltaPct);
  void setMaskOpacityPct(uint8_t pct);
  uint8_t maskOpacityPct() const { return static_cast<uint8_t>((static_cast<uint32_t>(maskAlpha_) * 100U + 127U) / 255U); }
  bool isAnimating() const;
  void setBrightness(uint8_t pct) { display_.setBrightness(pct); }
  uint8_t brightness() const { return display_.brightness(); }
  void cycleUserBrightness();
  void adjustUserBrightness(int32_t deltaPct);
  void setUserBrightnessPct(uint8_t pct);
  uint8_t userBrightnessPct() const { return userBrightnessPct_; }
  void setBleUiState(bool connected, bool pendingApproval, bool allowSelected,
                     const char* pendingName = nullptr);
  void setBleForgetModal(bool active, bool confirmYes, const char* targetAddr,
                         const char* targetName = nullptr);
  void setWifiForgetModal(bool active, bool confirmYes, const char* targetSsid);

  void showMessage(const char* headline, const char* line1, const char* line2,
                   const CoverArt* cover = nullptr);

  void renderHome(uint8_t cursor, const PlayerSnapshot& snap, const SdMusicLibrary& lib,
                  const WifiTransferView& wifiView, const CoverArt* cover);
  void renderBrowser(const char* currentDir, const SdBrowserItem* items,
                     uint16_t count, uint16_t cursor, const CoverArt* cover);
  void renderPlayer(const PlayerSnapshot& snap, AudioCodecType codec,
                    const LrcLyrics* lyrics, const CoverArt* cover);
  void renderEffects(uint8_t cursor, AudioEffect activeEffect, const CoverArt* cover);
  void renderSystemInfo(uint8_t cursor, const SystemInfoView& info, const CoverArt* cover);
  void renderBleDevices(uint8_t cursor, bool bleEnabled, const BleDeviceView* devices,
                        uint8_t count, const CoverArt* cover);
  void renderWifiManage(uint8_t cursor, bool wifiEnabled, const WifiTransferView& wifiView,
                        const WifiSavedView* wifis, uint8_t count, const CoverArt* cover);
  void renderWifiBusyScreen(const WifiTransferView& view, const CoverArt* cover);

 private:
  float stepTime();
  void updateAccentSprings(const CoverArt* cover, float dt);
  void ensurePosterBackground(const CoverArt* cover, bool deepMask);
  void blitBackground(const CoverArt* cover, bool deepMask);
  void drawJellyPill(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r,
                     uint16_t accent, float velocity);
  void drawFloatingHud(float dt);
  void drawBleIcon(int16_t cx, int16_t cy, uint16_t color);
  void drawBleStatusBadge();
  void drawBleApprovalModal();
  void drawBleForgetModal();
  void drawWifiForgetModal();
  void finishFrame(uint32_t frameStartUs, float dt = -1.0f);
  void drawCodecBadge(int16_t x, int16_t y, AudioCodecType codec);
  void drawMiniEq(int16_t x, int16_t y, bool playing, uint16_t color);
  void drawFolderIcon(int16_t x, int16_t y, uint16_t color);
  void drawMusicIcon(int16_t x, int16_t y, uint16_t color);
  void drawUpIcon(int16_t x, int16_t y, uint16_t color);
  void drawHomeItemIcon(uint8_t index, int16_t cx, int16_t cy, uint16_t color);

  void setTransparentFont(const uint8_t* font);
  void selectFontForCodepoint(uint32_t cp);
  int16_t measureUtf8Width(const char* text);
  void drawUtf8(const char* text, int16_t x, int16_t baselineY, uint16_t fg);
  void drawUtf8Centered(const char* text, int16_t cx, int16_t baselineY, uint16_t fg);
  void drawUtf8Clipped(const char* text, int16_t x, int16_t baselineY, int16_t maxWidth,
                       uint16_t fg);
  void drawUtf8Marquee(const char* text, int16_t x, int16_t baselineY, int16_t maxWidth,
                       uint16_t fg, uint32_t nowMs);

  static uint16_t codecBadgeColor(AudioCodecType codec);
  static void formatTime(uint32_t totalSeconds, char out[6]);

  St7789Dma display_;
  PsramCanvas16 canvas_;
  U8G2_FOR_ADAFRUIT_GFX u8g2_;
  const uint8_t* activeFont_ = nullptr;

  // Pre-baked 240x320 full-screen poster + dark mask cache in PSRAM
  uint16_t* posterBg_ = nullptr;
  uint32_t cachedCoverRev_ = 0xFFFFFFFFU;
  bool cachedHasCover_ = false;
  bool cachedDeepMask_ = false;
  uint8_t cachedMaskAlpha_ = 0;
  uint8_t maskAlpha_ = 160;  // ~63% black translucent overlay (adjustable)
  uint8_t userBrightnessPct_ = 100;
  bool bleConnected_ = false;
  bool blePendingApproval_ = false;
  bool bleAllowSelected_ = true;
  char blePendingName_[32]{};
  bool bleForgetActive_ = false;
  bool bleForgetYes_ = false;
  char bleForgetAddr_[24]{};
  char bleForgetName_[32]{};
  bool wifiForgetActive_ = false;
  bool wifiForgetYes_ = false;
  char wifiForgetSsid_[36]{};

  uint32_t lastFrameMs_ = 0;
  UiScreen activeScreen_ = UiScreen::Home;

  // Jelly spring states
  SpringFloat pageSlideSpring_;
  SpringFloat homeCursorSpring_;
  SpringFloat browserCursorSpring_;
  SpringFloat browserScrollSpring_;
  SpringFloat effectsCursorSpring_;
  SpringFloat sysCursorSpring_;
  SpringFloat lyricScrollSpring_;
  SpringFloat coverBounceSpring_;
  SpringFloat hudYSpring_;
  SpringFloat accentRSpring_;
  SpringFloat accentGSpring_;
  SpringFloat accentBSpring_;

  // Floating HUD state
  HudKind hudKind_ = HudKind::None;
  uint32_t hudExpireMs_ = 0;
  uint8_t hudVolumePct_ = 0;
  int32_t hudSeekDeltaSec_ = 0;
  uint32_t hudSeekTargetMs_ = 0;
  uint32_t hudSeekDurationMs_ = 0;
  char hudToast_[48]{};

  // Track/lyric transition tracking
  int32_t lastLyricIdx_ = -1;
  const LrcLyrics* lastLyricsPtr_ = nullptr;
  uint16_t lastBrowserCount_ = 0xFFFF;
  String lastBrowserDir_;
  uint32_t marqueeStartMs_ = 0;
  const char* lastMarqueeText_ = nullptr;

  // Frame-rate telemetry
  uint32_t perfAccumDrawUs_ = 0;
  uint32_t perfAccumPushUs_ = 0;
  uint32_t perfFrames_ = 0;
  uint32_t perfLastLogMs_ = 0;
};
