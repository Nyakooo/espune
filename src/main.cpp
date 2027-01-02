#include <Arduino.h>
#include <Preferences.h>

#include "audio_engine.h"
#include "audio_mp3.h"
#include "ble_remote.h"
#include "config.h"
#include "cover_art.h"
#include "ec11_encoder.h"
#include "lrc_parser.h"
#include "player_state.h"
#include "player_ui.h"
#include "sd_library.h"
#include "wifi_file_server.h"

namespace {

constexpr uint32_t kDoubleClickWindowMs = 350UL;
constexpr uint8_t kHomeMenuCount = 5;

enum class AppMode : uint8_t {
  Error = 0,
  Home,
  Browser,
  Player,
  Effects,
  SystemInfo,
  BleDevices,
  WifiManage,
};

SdMusicLibrary sdLibrary;
Mp3FileAudioSource mp3Source(sdLibrary);
AudioEngine audioEngine(mp3Source);
PlayerUI playerUI;
LrcLyrics activeLyrics;
CoverArt activeCover;
uint16_t loadedMetaTrackIdx = 0xFFFF;
String loadedMetaPath;
Ec11Encoder ec11Encoder(EC11_S1_PIN, EC11_S2_PIN, EC11_KEY_PIN,
                        ENCODER_INVERT_DIR, EC11_PULSES_PER_DETENT,
                        EC11_KEY_DEBOUNCE_MS, EC11_KEY_LONG_PRESS_MS);
QueueHandle_t ec11Queue = nullptr;
BleRemoteService bleRemote;
WifiFileServer wifiFileServer(sdLibrary);
volatile bool pendingStartWifiFromBle = false;
volatile bool pendingStopWifiFromBle = false;
volatile bool pendingSdReload = false;
volatile bool pendingWifiStatusPush = false;
volatile bool pausedForWifiTransfer = false;
uint32_t wifiResumeAtMs = 0;
bool bleAllowSelected = true;
bool bleForgetConfirmActive = false;
bool bleForgetConfirmYes = false;
String bleForgetTargetAddr;
String bleForgetTargetName;
bool wifiForgetConfirmActive = false;
bool wifiForgetConfirmYes = false;
String wifiForgetTargetSsid;
BleConnState prevBleState = BleConnState::Disconnected;
uint32_t lastBleStatusPushMs = 0;

void ec11InputTask(void* /*arg*/) {
  while (true) {
    const Ec11PollResult ev = ec11Encoder.poll(millis());
    if (ev.detentDelta != 0 || ev.pushTurnDelta != 0 || ev.button != Ec11ButtonEvent::None) {
      if (ec11Queue != nullptr) {
        xQueueSend(ec11Queue, &ev, 0);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(5));  // 200 Hz sampling: catches even ultra-fast 25ms taps!
  }
}

AppMode appMode = AppMode::Error;
uint8_t homeCursor = 1;  // Default highlight on "音乐库" at boot
uint16_t browserCursor = 0;
uint8_t effectsCursor = 0;
uint8_t sysCursor = 0;
uint8_t bleDevCursor = 0;
uint8_t wifiManageCursor = 0;
PlayMode desiredPlayMode = PlayMode::ListLoop;
AudioEffect desiredEffect = AudioEffect::Original;
uint8_t desiredVolumePct = AUDIO_DEFAULT_VOLUME;

Preferences nvsPrefs;
String nvsLastDir;
String nvsLastTrack;
uint32_t nvsLastPosMs = 0;
uint32_t lastPosSaveMs = 0;
constexpr uint32_t kPosSaveIntervalMs = 10000UL;

void saveSettingsToNvs() {
  if (!nvsPrefs.begin("espune", false)) return;
  nvsPrefs.putUChar("vol", desiredVolumePct);
  nvsPrefs.putUChar("mode", static_cast<uint8_t>(desiredPlayMode));
  nvsPrefs.putUChar("fx", static_cast<uint8_t>(desiredEffect));
  nvsPrefs.putUChar("bright", playerUI.userBrightnessPct());
  nvsPrefs.putUChar("mask", playerUI.maskOpacityPct());
  nvsPrefs.end();
}

void savePlaybackToNvs(const char* dirPath, const char* trackPath, uint32_t posMs) {
  if (trackPath == nullptr || trackPath[0] == '\0') return;
  const String dirStr(dirPath != nullptr && dirPath[0] != '\0' ? dirPath : "/");
  const String trkStr(trackPath);
  const bool sameTrack = (nvsLastTrack == trkStr && nvsLastDir == dirStr);
  const uint32_t posDiff = (posMs > nvsLastPosMs) ? (posMs - nvsLastPosMs) : (nvsLastPosMs - posMs);
  if (sameTrack && posDiff < 2000U) return;

  if (!nvsPrefs.begin("espune", false)) return;
  if (nvsLastDir != dirStr) {
    nvsPrefs.putString("dir", dirStr);
    nvsLastDir = dirStr;
  }
  if (nvsLastTrack != trkStr) {
    nvsPrefs.putString("track", trkStr);
    nvsLastTrack = trkStr;
  }
  nvsPrefs.putUInt("posMs", posMs);
  nvsLastPosMs = posMs;
  nvsPrefs.end();
}

bool restoreLastTrackFromNvs() {
  if (!nvsPrefs.begin("espune", true)) return false;
  desiredVolumePct = nvsPrefs.getUChar("vol", AUDIO_DEFAULT_VOLUME);
  if (desiredVolumePct > 100) desiredVolumePct = AUDIO_DEFAULT_VOLUME;
  const uint8_t savedMode = nvsPrefs.getUChar("mode", static_cast<uint8_t>(PlayMode::ListLoop));
  if (savedMode < 3U) desiredPlayMode = static_cast<PlayMode>(savedMode);
  const uint8_t savedFx = nvsPrefs.getUChar("fx", static_cast<uint8_t>(AudioEffect::Original));
  if (savedFx < static_cast<uint8_t>(AudioEffect::Count)) {
    desiredEffect = static_cast<AudioEffect>(savedFx);
  }
  const uint8_t savedBright = nvsPrefs.getUChar("bright", 100);
  const uint8_t savedMask = nvsPrefs.getUChar("mask", 63);
  const String savedDir = nvsPrefs.getString("dir", "");
  const String savedTrack = nvsPrefs.getString("track", "");
  const uint32_t savedPosMs = nvsPrefs.getUInt("posMs", 0);
  nvsPrefs.end();

  playerUI.setUserBrightnessPct(savedBright);
  playerUI.setMaskOpacityPct(savedMask);
  nvsLastDir = savedDir;
  nvsLastTrack = savedTrack;
  nvsLastPosMs = savedPosMs;

  Serial.printf("[NVS] Restored settings: vol=%u%% mode=%u fx=%u bright=%u%% mask=%u%%\n",
                static_cast<unsigned>(desiredVolumePct),
                static_cast<unsigned>(desiredPlayMode),
                static_cast<unsigned>(desiredEffect),
                static_cast<unsigned>(playerUI.userBrightnessPct()),
                static_cast<unsigned>(playerUI.maskOpacityPct()));

  if (savedTrack.isEmpty() || !sdLibrary.isMounted()) {
    return false;
  }

  const String dirToOpen = savedDir.isEmpty() ? String("/") : savedDir;
  if (!sdLibrary.listDirectory(dirToOpen.c_str())) {
    return false;
  }

  uint16_t startIdx = 0;
  sdLibrary.lock();
  if (!sdLibrary.loadPlaylistFromCurrentDir(savedTrack.c_str(), &startIdx)) {
    sdLibrary.unlock();
    return false;
  }
  // Verify the matched track actually matches savedTrack
  const SdTrackEntry* matched = sdLibrary.trackAt(startIdx);
  if (matched == nullptr || matched->fullPath == nullptr ||
      strcmp(matched->fullPath, savedTrack.c_str()) != 0) {
    sdLibrary.unlock();
    return false;
  }

  if (!mp3Source.begin(startIdx)) {
    sdLibrary.unlock();
    return false;
  }
  sdLibrary.unlock();

  // Start PAUSED at the saved position so user can resume with one tap without sudden audio blast
  if (!audioEngine.begin(desiredVolumePct, startIdx, true, savedPosMs)) {
    return false;
  }
  audioEngine.sendCommand(CommandType::SetPlayMode, static_cast<uint16_t>(desiredPlayMode));
  audioEngine.sendCommand(CommandType::SetEffect, static_cast<uint16_t>(desiredEffect));

  // Position browser cursor on the restored track
  for (uint16_t i = 0; i < sdLibrary.browserCount(); ++i) {
    const SdBrowserItem* it = sdLibrary.browserItemAt(i);
    if (it != nullptr && it->fullPath != nullptr && strcmp(it->fullPath, savedTrack.c_str()) == 0) {
      browserCursor = i;
      break;
    }
  }

  Serial.printf("[NVS] Restored last track: %s @ %lu ms (PAUSED)\n",
                savedTrack.c_str(), static_cast<unsigned long>(savedPosMs));
  return true;
}

// BOOT button state (active LOW)
bool lastRawBtn = true;
bool stableBtn = true;
uint32_t lastBounceMs = 0;
uint32_t pressStartMs = 0;
bool longPressFired = false;
bool pendingSingleClick = false;
uint32_t lastReleaseMs = 0;

uint32_t lastUiRenderMs = 0;
uint32_t lastUserActivityMs = 0;
uint32_t lastBackActionMs = 0;
bool uiForceRedraw = true;
constexpr uint32_t kBackRepeatCooldownMs = 430UL;
constexpr uint32_t kBacklightDimTimeoutMs = 30000UL;
constexpr uint8_t kBacklightActivePct = 100;
constexpr uint8_t kBacklightDimPct = 35;

void noteUserActivity(uint32_t nowMs) {
  lastUserActivityMs = nowMs;
  uiForceRedraw = true;
  if (playerUI.brightness() != playerUI.userBrightnessPct()) {
    playerUI.setBrightness(playerUI.userBrightnessPct());
  }
}

// Coalesced scrubbing state (merges rapid Push+Turn detents into a single smooth seek!)
int32_t pendingSeekSec = 0;
uint32_t pendingSeekCommitMs = 0;
constexpr uint32_t kSeekCoalesceMs = 180UL;

const char* statusName(PlaybackStatus status) {
  return (status == PlaybackStatus::Playing) ? "PLAYING" : "PAUSED";
}

const char* effectName(AudioEffect effect) {
  return audioEffectNameZh(effect);
}

AudioCodecType activeTrackCodec(const PlayerSnapshot& snap) {
  sdLibrary.lock();
  const SdTrackEntry* trk = sdLibrary.trackAt(snap.trackIndex);
  const AudioCodecType c = (trk != nullptr) ? trk->codec : AudioCodecType::Mp3;
  sdLibrary.unlock();
  return c;
}

void printStatus(const char* prefix, const PlayerSnapshot& snap) {
  const uint32_t posSec = snap.positionMs / 1000U;
  const uint32_t durSec = snap.durationMs / 1000U;
  Serial.printf(
      "%s %s | %u/%u | FX: %s | %s | \"%s\" | VOL %u%% | %02lu:%02lu/%02lu:%02lu\n",
      prefix, statusName(snap.status), static_cast<unsigned>(snap.trackIndex + 1U),
      static_cast<unsigned>(snap.trackCount), effectName(snap.effect),
      playModeLabel(snap.playMode),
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
  Serial.println("  f / j       : Seek forward / backward 5s");
  Serial.println("  e / E       : Next / Prev audio effect (6 Termune presets)");
  Serial.println("  m           : Cycle play mode (ListLoop / SingleLoop / Shuffle)");
  Serial.println("  + / -       : Volume +/- 5%");
  Serial.println("  s           : Remount TF card & open root browser");
  Serial.println("  w / a / z   : Toggle Wi-Fi STA / Start AP / Toggle BLE");
  Serial.println("  i           : Print Heap / PSRAM / BLE / Wi-Fi diagnostics");
  Serial.println("  h           : Help & current status");
  Serial.println("EC11 (S1=40, S2=41, KEY=39):");
  Serial.println("  Home   : rotate=Move, short=Enter, long(600ms)=Now Playing");
  Serial.println("  Browser: rotate=Move, short=Open/Play, long(600ms)=Up / Home");
  Serial.println("  Player : rotate=Vol +/-, push+rotate=Seek +/-5s, short=Play/Pause, long(600ms)=Home");
  Serial.println("  Effects: rotate=Live Switch DSP, short=Apply & Back, long(600ms)=Home");
}

void printDirectoryToSerial() {
  Serial.printf("[SD] 当前目录: %s (共 %u 项)\n",
                sdLibrary.currentDir(), static_cast<unsigned>(sdLibrary.browserCount()));
  const uint16_t preview = (sdLibrary.browserCount() < 10U) ? sdLibrary.browserCount() : 10U;
  for (uint16_t i = 0; i < preview; ++i) {
    const SdBrowserItem* it = sdLibrary.browserItemAt(i);
    if (it != nullptr) {
      Serial.printf("  [%u] %s %s\n", static_cast<unsigned>(i),
                    it->isDir ? "[DIR]" : "[AUDIO]",
                    it->fullPath ? it->fullPath : "");
    }
  }
}

void switchScreen(AppMode nextMode, int16_t slideDir) {
  appMode = nextMode;
  switch (nextMode) {
    case AppMode::Home:       playerUI.onScreenEnter(UiScreen::Home, slideDir); break;
    case AppMode::Browser:    playerUI.onScreenEnter(UiScreen::Browser, slideDir); break;
    case AppMode::Player:     playerUI.onScreenEnter(UiScreen::Player, slideDir); break;
    case AppMode::Effects:    playerUI.onScreenEnter(UiScreen::Effects, slideDir); break;
    case AppMode::SystemInfo: playerUI.onScreenEnter(UiScreen::SystemInfo, slideDir); break;
    case AppMode::BleDevices: playerUI.onScreenEnter(UiScreen::BleDevices, slideDir); break;
    case AppMode::WifiManage: playerUI.onScreenEnter(UiScreen::WifiManage, slideDir); break;
    default: break;
  }
}

void openBrowserDir(const char* dirPath, int16_t slideDir = 1) {
  if (!sdLibrary.listDirectory(dirPath)) {
    Serial.printf("[SD] 打开目录失败: %s\n", dirPath ? dirPath : "/");
    return;
  }
  browserCursor = 0;
  printDirectoryToSerial();
  switchScreen(AppMode::Browser, slideDir);
}

void mountAndOpenHome() {
  playerUI.showMessage("MOUNTING TF...", "HSPI 10MHz -> 4MHz", "PLEASE WAIT");
  Serial.println("[SD] 正在挂载 TF 卡 (HSPI: CS=16, SCK=17, MOSI=18, MISO=8)...");

  if (!sdLibrary.mount()) {
    appMode = AppMode::Error;
    char diag[32]{};
    snprintf(diag, sizeof(diag), "CMD0 R1=0x%02X", static_cast<unsigned>(sdLibrary.lastDiagR1()));
    Serial.printf("[SD] 挂载失败! %s\n", diag);
    playerUI.showMessage("NO TF CARD", diag, "短按旋钮重试");
    return;
  }

  Serial.printf("[SD] 挂载成功! 频率=%lu Hz, 类型=%s, 容量=%llu MB, PSRAM=%lu MB\n",
                static_cast<unsigned long>(sdLibrary.activeFreqHz()),
                sdLibrary.cardTypeName(),
                static_cast<unsigned long long>(sdLibrary.cardSizeMB()),
                static_cast<unsigned long>(ESP.getPsramSize() / (1024UL * 1024UL)));

  sdLibrary.listDirectory("/");
  printDirectoryToSerial();
  switchScreen(AppMode::Home, 1);
  playerUI.triggerToast("TF 卡已就绪");
}

void syncTrackAssets(uint16_t trackIndex) {
  sdLibrary.lock();
  const SdTrackEntry* trk = sdLibrary.trackAt(trackIndex);
  if (trk == nullptr || trk->fullPath == nullptr) {
    sdLibrary.unlock();
    activeLyrics.clear();
    activeCover.clear();
    loadedMetaTrackIdx = 0xFFFF;
    loadedMetaPath = "";
    return;
  }
  if (loadedMetaTrackIdx == trackIndex && loadedMetaPath == trk->fullPath) {
    sdLibrary.unlock();
    return;
  }
  loadedMetaTrackIdx = trackIndex;
  loadedMetaPath = trk->fullPath;
  activeLyrics.loadForAudioPath(loadedMetaPath.c_str());
  activeCover.loadForAudioPath(loadedMetaPath.c_str());
  sdLibrary.unlock();
}

void startPlayingSelectedTrack(const SdBrowserItem& item) {
  String chosenPath = (item.fullPath != nullptr) ? String(item.fullPath) : String("");

  // Clicking the already-loaded track simply enters the Player screen (resuming if paused)
  // instead of restarting from 0:00.
  if (audioEngine.isInitialized() && !chosenPath.isEmpty() && chosenPath == loadedMetaPath) {
    const PlayerSnapshot snap = audioEngine.snapshot();
    if (snap.status == PlaybackStatus::Paused) {
      audioEngine.sendCommand(CommandType::TogglePlayPause);
    }
    switchScreen(AppMode::Player, 1);
    noteUserActivity(millis());
    return;
  }

  uint16_t startIdx = 0;

  sdLibrary.lock();
  if (!sdLibrary.loadPlaylistFromCurrentDir(chosenPath.c_str(), &startIdx)) {
    sdLibrary.unlock();
    Serial.println("[SD] 当前目录无可播放音频");
    playerUI.triggerToast("目录无可播放歌曲");
    return;
  }

  if (!audioEngine.isInitialized()) {
    if (!mp3Source.begin(startIdx)) {
      sdLibrary.unlock();
      Serial.printf("[PLAY] 打开曲目失败: %s\n", chosenPath.c_str());
      playerUI.triggerToast("解码失败");
      return;
    }
    sdLibrary.unlock();
    if (!audioEngine.begin(desiredVolumePct, startIdx)) {
      Serial.println("[INIT] I2S 启动失败!");
      return;
    }
    audioEngine.sendCommand(CommandType::SetPlayMode, static_cast<uint16_t>(desiredPlayMode));
    audioEngine.sendCommand(CommandType::SetEffect, static_cast<uint16_t>(desiredEffect));
    Serial.printf("[INIT] I2S OK (BCLK=%d, LRC=%d, DOUT=%d)\n",
                  I2S_BCLK, I2S_LRC, I2S_DOUT);
  } else {
    sdLibrary.unlock();
    audioEngine.sendCommand(CommandType::SelectTrack, startIdx);
    delay(20);
  }

  syncTrackAssets(startIdx);
  savePlaybackToNvs(sdLibrary.currentDir(), chosenPath.c_str(), 0);
  switchScreen(AppMode::Player, 1);
  playerUI.triggerCoverBounce();
  noteUserActivity(millis());
  Serial.printf("[PLAY] 开始播放: %s (目录内第 %u/%u 首)\n",
                chosenPath.c_str(), static_cast<unsigned>(startIdx + 1U),
                static_cast<unsigned>(sdLibrary.trackCount()));
}

PlayerSnapshot dispatchCommand(const char* sourceTag, CommandType cmd, uint16_t arg = 0) {
  PlayerSnapshot snap{};
  if (!audioEngine.isInitialized()) {
    Serial.printf("[%s] 尚未开始播放，请先在音乐库选歌\n", sourceTag);
    return snap;
  }

  const uint32_t prevSeq = audioEngine.snapshot().stateSeq;
  if (!audioEngine.sendCommand(cmd, arg)) {
    Serial.printf("[%s] Command queue busy\n", sourceTag);
    return audioEngine.snapshot();
  }

  const uint32_t startMs = millis();
  snap = audioEngine.snapshot();
  while (snap.stateSeq == prevSeq && (millis() - startMs) < 50UL) {
    delay(2);
    snap = audioEngine.snapshot();
  }
  printStatus(sourceTag, snap);
  return snap;
}

void handleBrowserStep(int32_t delta) {
  const uint16_t cnt = sdLibrary.browserCount();
  if (cnt == 0 || delta == 0) return;

  int32_t next = static_cast<int32_t>(browserCursor) + delta;
  while (next < 0) next += cnt;
  next %= cnt;
  browserCursor = static_cast<uint16_t>(next);
}

void handleBrowserEnter() {
  const SdBrowserItem* item = sdLibrary.browserItemAt(browserCursor);
  if (item == nullptr) return;

  if (item->isDir) {
    openBrowserDir(item->fullPath, item->isParent ? -1 : 1);
  } else {
    startPlayingSelectedTrack(*item);
  }
}

void handleBrowserBack() {
  if (strcmp(sdLibrary.currentDir(), "/") != 0) {
    String parent = sdLibrary.parentDirOf(sdLibrary.currentDir());
    openBrowserDir(parent.c_str(), -1);
  } else {
    switchScreen(AppMode::Home, -1);
  }
}

void handleHomeEnter() {
  switch (homeCursor) {
    case 0:  // 正在播放
      if (audioEngine.isInitialized()) {
        switchScreen(AppMode::Player, 1);
      } else {
        playerUI.triggerToast("请先在音乐库选歌");
      }
      break;
    case 1:  // 音乐库
      if (!sdLibrary.isMounted()) {
        mountAndOpenHome();
      } else {
        if (sdLibrary.browserCount() == 0) {
          sdLibrary.listDirectory("/");
        }
        switchScreen(AppMode::Browser, 1);
      }
      break;
    case 2:  // 音效空间
      effectsCursor = static_cast<uint8_t>(
          audioEngine.isInitialized() ? audioEngine.snapshot().effect : desiredEffect);
      switchScreen(AppMode::Effects, 1);
      break;
    case 3:  // 循环模式 (支持未播放歌曲时直接设置)
      desiredPlayMode = static_cast<PlayMode>((static_cast<uint8_t>(desiredPlayMode) + 1U) % 3U);
      if (audioEngine.isInitialized()) {
        dispatchCommand("[HOME:MODE]", CommandType::SetPlayMode,
                        static_cast<uint16_t>(desiredPlayMode));
      }
      saveSettingsToNvs();
      {
        char msg[36];
        snprintf(msg, sizeof(msg), "模式: %s", playModeLabel(desiredPlayMode));
        playerUI.triggerToast(msg);
      }
      break;
    case 4:  // 系统信息
      sysCursor = 0;
      switchScreen(AppMode::SystemInfo, 1);
      break;
    default:
      break;
  }
}

void enterWifiTransferMode();
void exitWifiTransferMode();
void pushWifiStatusToBle();

void pauseIfTargetActiveTrack(const char* path) {
  if (!audioEngine.isInitialized() || path == nullptr || path[0] == '\0' || loadedMetaPath.isEmpty()) {
    return;
  }
  const String target(path);
  const bool matches = (loadedMetaPath == target) || loadedMetaPath.startsWith(target + "/");
  if (matches) {
    pausedForWifiTransfer = false;  // Do not auto-resume a deleted/renamed/overwritten file
    if (audioEngine.snapshot().status == PlaybackStatus::Playing) {
      audioEngine.sendCommand(CommandType::Pause);
      delay(40);
    }
  }
}

void pollSerial() {
  while (Serial.available() > 0) {
    const int ch = Serial.read();
    if (ch == '\r' || ch == '\n') continue;

    switch (ch) {
      case 'p':
      case 'P':
      case ' ':
        dispatchCommand("[CMD:PLAY/PAUSE]", CommandType::TogglePlayPause);
        playerUI.triggerCoverBounce();
        break;
      case 'n':
      case 'N':
        if (appMode == AppMode::Browser) handleBrowserStep(1);
        else dispatchCommand("[CMD:NEXT]", CommandType::NextTrack);
        break;
      case 'b':
      case 'B':
        if (appMode == AppMode::Browser) handleBrowserStep(-1);
        else dispatchCommand("[CMD:PREV]", CommandType::PrevTrack);
        break;
      case 'r':
      case 'R':
        dispatchCommand("[CMD:RESTART]", CommandType::RestartTrack);
        break;
      case 'f':
      case 'F': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:SEEK+]", CommandType::SeekForward, 5);
        playerUI.triggerSeekHud(5, snap.positionMs, snap.durationMs);
        break;
      }
      case 'j':
      case 'J': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:SEEK-]", CommandType::SeekBackward, 5);
        playerUI.triggerSeekHud(-5, snap.positionMs, snap.durationMs);
        break;
      }
      case 'e': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:FX+]", CommandType::ToggleEffect);
        playerUI.triggerToast(audioEffectNameZh(snap.effect));
        break;
      }
      case 'E': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:FX-]", CommandType::PrevEffect);
        playerUI.triggerToast(audioEffectNameZh(snap.effect));
        break;
      }
      case 'm':
      case 'M': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:MODE]", CommandType::CyclePlayMode);
        playerUI.triggerToast(playModeLabel(snap.playMode));
        break;
      }
      case 'd':
      case 'D': {
        playerUI.cycleMaskOpacity();
        char msg[32];
        snprintf(msg, sizeof(msg), "遮罩浓度: %u%%", static_cast<unsigned>(playerUI.maskOpacityPct()));
        playerUI.triggerToast(msg);
        break;
      }
      case '+':
      case '=': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:VOL+]", CommandType::VolumeUp);
        playerUI.triggerVolumeHud(snap.volumePct);
        break;
      }
      case '-':
      case '_': {
        const PlayerSnapshot snap = dispatchCommand("[CMD:VOL-]", CommandType::VolumeDown);
        playerUI.triggerVolumeHud(snap.volumePct);
        break;
      }
      case 'z': {
        const bool nextOn = !bleRemote.isEnabled();
        bleRemote.setEnabled(nextOn);
        Serial.printf("[CMD:BLE] enabled=%d\n", nextOn ? 1 : 0);
        uiForceRedraw = true;
        break;
      }
      case 'w':
      case 'W': {
        if (wifiFileServer.isActive()) {
          exitWifiTransferMode();
        } else {
          enterWifiTransferMode();
        }
        break;
      }
      case 'a':
      case 'A': {
        wifiFileServer.startAp();
        pushWifiStatusToBle();
        uiForceRedraw = true;
        break;
      }
      case 'i':
      case 'I': {
        const WifiTransferView wv = wifiFileServer.view();
        Serial.printf("[DIAG] Heap=%lu KB (maxBlk=%lu KB) | PSRAM=%lu KB | BLE=%s(peers=%u) | WiFi=%s mode=%u ip=%s http=%d | Playing=%d\n",
                      static_cast<unsigned long>(ESP.getFreeHeap() / 1024UL),
                      static_cast<unsigned long>(ESP.getMaxAllocHeap() / 1024UL),
                      static_cast<unsigned long>(ESP.getFreePsram() / 1024UL),
                      bleRemote.isEnabled() ? "ON" : "OFF",
                      static_cast<unsigned>(bleRemote.connectedPeerCount()),
                      wifiFileServer.isActive() ? "ON" : "OFF",
                      static_cast<unsigned>(wv.mode),
                      wv.ip[0] ? wv.ip : "-",
                      wifiFileServer.isHttpRunning() ? 1 : 0,
                      (audioEngine.isInitialized() && audioEngine.snapshot().status == PlaybackStatus::Playing) ? 1 : 0);
        BleDeviceView bl[BleRemoteService::kMaxTrustedDevices + 2]{};
        const uint8_t bcnt = bleRemote.listManagedDevices(bl, BleRemoteService::kMaxTrustedDevices + 2);
        for (uint8_t k = 0; k < bcnt; ++k) {
          Serial.printf("  [BLE#%u] addr=%s name=\"%s\" online=%d\n",
                        static_cast<unsigned>(k), bl[k].addr, bl[k].name, bl[k].connected ? 1 : 0);
        }
        break;
      }
      case 's':
      case 'S':
        mountAndOpenHome();
        break;
      case 'h':
      case 'H':
      case '?':
        printHelp();
        if (audioEngine.isInitialized()) {
          printStatus("[STATUS]", audioEngine.snapshot());
        } else if (sdLibrary.isMounted()) {
          printDirectoryToSerial();
        }
        break;
      default:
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
      if (appMode == AppMode::Error) {
        mountAndOpenHome();
        return;
      }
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
    if (audioEngine.isInitialized()) {
      const PlayerSnapshot snap = dispatchCommand("[BTN:LONG_FX]", CommandType::ToggleEffect);
      playerUI.triggerToast(audioEffectNameZh(snap.effect));
    }
  }

  if (pendingSingleClick && stableBtn && (nowMs - lastReleaseMs) > kDoubleClickWindowMs) {
    pendingSingleClick = false;
    if (appMode == AppMode::Home) {
      handleHomeEnter();
    } else if (appMode == AppMode::Browser) {
      handleBrowserEnter();
    } else {
      dispatchCommand("[BTN:SHORT]", CommandType::TogglePlayPause);
      playerUI.triggerCoverBounce();
    }
  }
}

void pushWifiStatusToBle() {
  if (!bleRemote.isAuthorized()) return;
  if (wifiFileServer.isActive()) {
    const WifiTransferView wv = wifiFileServer.view();
    if (wv.ip[0] != '\0') {
      bleRemote.sendLine((String("WIFI|IP|") + wv.ip).c_str());
    }
  } else {
    bleRemote.sendLine("WIFI|OFF");
  }
}

void enterWifiTransferMode() {
  // Start Wi-Fi STA (or AP if no router saved) without disabling BLE or trapping the user
  playerUI.showMessage("正在开启 Wi-Fi", "正在连接路由器...", "请稍候", &activeCover);
  const bool ok = (wifiFileServer.savedWifiCount() > 0)
                      ? wifiFileServer.startSta(-1)
                      : wifiFileServer.startAp();
  if (ok) {
    const WifiTransferView wv = wifiFileServer.view();
    char msg[40];
    snprintf(msg, sizeof(msg), "%s %s",
             (wv.mode == WifiTransferMode::StaReady) ? "已连" : "热点", wv.ip);
    playerUI.triggerToast(msg);
  } else {
    const char* reason = wifiFileServer.lastFailReason();
    playerUI.triggerToast((reason != nullptr && reason[0] != '\0') ? reason : "连接失败(需2.4G)");
  }
  pushWifiStatusToBle();
  uiForceRedraw = true;
}

void exitWifiTransferMode() {
  wifiFileServer.stop();
  pushWifiStatusToBle();
  if (sdLibrary.isMounted()) {
    sdLibrary.listDirectory(sdLibrary.currentDir());
  }
  playerUI.triggerToast("Wi-Fi 已关闭");
  uiForceRedraw = true;
}

void handleEc11Event(const Ec11PollResult& ev) {
  const uint32_t now = millis();
  noteUserActivity(now);

  // Intercept input when Bluetooth connection approval modal is active
  if (bleRemote.isPendingApproval()) {
    if (ev.detentDelta != 0) {
      // Directional: CW -> right ("允许"), CCW -> left ("拒绝")
      bleAllowSelected = (ev.detentDelta > 0);
      uiForceRedraw = true;
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      if (bleAllowSelected) {
        bleRemote.approveConnection();
        playerUI.triggerToast("蓝牙已连接");
      } else {
        bleRemote.rejectConnection();
        playerUI.triggerToast("已拒绝蓝牙");
      }
      uiForceRedraw = true;
    } else if (ev.button == Ec11ButtonEvent::LongPress) {
      bleRemote.rejectConnection();
      playerUI.triggerToast("已拒绝蓝牙");
      uiForceRedraw = true;
    }
    return;
  }

  if (appMode == AppMode::Error) {
    if (ev.button != Ec11ButtonEvent::None) {
      mountAndOpenHome();
    }
    return;
  }

  // Enforce a steady minimum interval between consecutive hold-back steps
  // (measured AFTER the previous directory/screen transition finished, so slow SD reads never compress it)
  bool isBackHold = false;
  if (ev.button == Ec11ButtonEvent::LongPress) {
    isBackHold = true;
  } else if (ev.button == Ec11ButtonEvent::LongPressRepeat) {
    if ((now - lastBackActionMs) >= kBackRepeatCooldownMs) {
      isBackHold = true;
    }
  }

  if (appMode == AppMode::Home) {
    if (ev.detentDelta != 0) {
      int32_t next = static_cast<int32_t>(homeCursor) + ev.detentDelta;
      while (next < 0) next += kHomeMenuCount;
      homeCursor = static_cast<uint8_t>(next % kHomeMenuCount);
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      handleHomeEnter();
    } else if (ev.button == Ec11ButtonEvent::LongPress && audioEngine.isInitialized()) {
      switchScreen(AppMode::Player, 1);
    }
    return;
  }

  if (appMode == AppMode::Browser) {
    if (ev.detentDelta != 0) {
      handleBrowserStep(ev.detentDelta);
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      handleBrowserEnter();
    } else if (isBackHold) {
      handleBrowserBack();
      lastBackActionMs = millis();
    }
    return;
  }

  if (appMode == AppMode::Effects) {
    constexpr uint8_t kFxCount = static_cast<uint8_t>(AudioEffect::Count);
    if (ev.detentDelta != 0) {
      int32_t next = static_cast<int32_t>(effectsCursor) + ev.detentDelta;
      while (next < 0) next += kFxCount;
      const uint8_t wrapped = static_cast<uint8_t>(next % kFxCount);
      if (wrapped != effectsCursor) {
        effectsCursor = wrapped;
        desiredEffect = static_cast<AudioEffect>(effectsCursor);
        if (audioEngine.isInitialized()) {
          dispatchCommand("[EC11:FX]", CommandType::SetEffect, effectsCursor);
        }
      }
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      desiredEffect = static_cast<AudioEffect>(effectsCursor);
      saveSettingsToNvs();
      playerUI.triggerToast(audioEffectNameZh(desiredEffect));
      if (audioEngine.isInitialized()) {
        dispatchCommand("[EC11:FX_APPLY]", CommandType::SetEffect, effectsCursor);
        switchScreen(AppMode::Player, 1);
      } else {
        switchScreen(AppMode::Home, -1);
      }
    } else if (isBackHold) {
      switchScreen(AppMode::Home, -1);
      lastBackActionMs = millis();
    }
    return;
  }

  if (appMode == AppMode::SystemInfo) {
    // Unified Push+Rotate fine adjustment for all slider settings (clamped, no wrap)
    if (ev.pushTurnDelta != 0) {
      if (sysCursor == 0) {
        playerUI.adjustUserBrightness(ev.pushTurnDelta * 5);
        saveSettingsToNvs();
        char msg[32];
        snprintf(msg, sizeof(msg), "屏幕亮度: %u%%",
                 static_cast<unsigned>(playerUI.userBrightnessPct()));
        playerUI.triggerToast(msg);
      } else if (sysCursor == 1) {
        playerUI.adjustMaskOpacity(ev.pushTurnDelta * 5);
        saveSettingsToNvs();
        char msg[32];
        snprintf(msg, sizeof(msg), "遮罩浓度: %u%%",
                 static_cast<unsigned>(playerUI.maskOpacityPct()));
        playerUI.triggerToast(msg);
      }
      return;
    }

    if (ev.detentDelta != 0) {
      constexpr int32_t kSysCount = 5;
      int32_t next = static_cast<int32_t>(sysCursor) + ev.detentDelta;
      while (next < 0) next += kSysCount;
      sysCursor = static_cast<uint8_t>(next % kSysCount);
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      if (sysCursor == 0) {
        playerUI.cycleUserBrightness();
        saveSettingsToNvs();
        char msg[32];
        snprintf(msg, sizeof(msg), "屏幕亮度: %u%%",
                 static_cast<unsigned>(playerUI.userBrightnessPct()));
        playerUI.triggerToast(msg);
      } else if (sysCursor == 1) {
        playerUI.cycleMaskOpacity();
        saveSettingsToNvs();
        char msg[32];
        snprintf(msg, sizeof(msg), "遮罩浓度: %u%%",
                 static_cast<unsigned>(playerUI.maskOpacityPct()));
        playerUI.triggerToast(msg);
      } else if (sysCursor == 2) {
        bleDevCursor = 0;
        switchScreen(AppMode::BleDevices, 1);
      } else if (sysCursor == 3) {
        wifiManageCursor = 0;
        switchScreen(AppMode::WifiManage, 1);
      } else {
        mountAndOpenHome();
      }
    } else if (isBackHold) {
      switchScreen(AppMode::Home, -1);
      lastBackActionMs = millis();
    }
    return;
  }

  if (appMode == AppMode::WifiManage) {
    if (wifiForgetConfirmActive) {
      if (ev.detentDelta != 0) {
        wifiForgetConfirmYes = (ev.detentDelta > 0);
        uiForceRedraw = true;
      }
      if (ev.button == Ec11ButtonEvent::ShortPress) {
        const String targetSsid = wifiForgetTargetSsid;
        const bool doDelete = wifiForgetConfirmYes;
        wifiForgetConfirmActive = false;
        wifiForgetConfirmYes = false;
        wifiForgetTargetSsid = "";
        if (doDelete) {
          if (wifiFileServer.forgetWifiBySsid(targetSsid.c_str())) {
            playerUI.triggerToast("已删除 Wi-Fi");
          }
        } else {
          // Actively connect to this specific saved router
          WifiSavedView list[WifiFileServer::kMaxSavedWifis]{};
          const uint8_t n = wifiFileServer.listSavedWifis(list, WifiFileServer::kMaxSavedWifis);
          int targetIdx = -1;
          for (uint8_t i = 0; i < n; ++i) {
            if (targetSsid == list[i].ssid) {
              targetIdx = static_cast<int>(i);
              break;
            }
          }
          if (targetIdx >= 0) {
            playerUI.showMessage("正在连接 Wi-Fi", targetSsid.c_str(), "请稍候...", &activeCover);
            if (wifiFileServer.startSta(targetIdx)) {
              const WifiTransferView wv = wifiFileServer.view();
              char msg[40];
              snprintf(msg, sizeof(msg), "已连 %s", wv.ip);
              playerUI.triggerToast(msg);
            } else {
              const char* reason = wifiFileServer.lastFailReason();
              playerUI.triggerToast((reason != nullptr && reason[0] != '\0') ? reason : "连接失败(需2.4G)");
            }
            pushWifiStatusToBle();
          }
        }
        uiForceRedraw = true;
      } else if (ev.button == Ec11ButtonEvent::LongPress) {
        wifiForgetConfirmActive = false;
        wifiForgetConfirmYes = false;
        wifiForgetTargetSsid = "";
        uiForceRedraw = true;
      }
      return;
    }

    static uint32_t lastWifiStepMs = 0;
    WifiSavedView list[WifiFileServer::kMaxSavedWifis]{};
    const uint8_t netCnt = wifiFileServer.listSavedWifis(list, 3);
    const uint8_t totalRows = static_cast<uint8_t>(2U + netCnt);
    if (ev.detentDelta != 0 && totalRows > 1U && (now - lastWifiStepMs) >= 80UL) {
      lastWifiStepMs = now;
      const int32_t step = (ev.detentDelta > 0) ? 1 : -1;
      int32_t next = static_cast<int32_t>(wifiManageCursor) + step;
      if (next < 0) next = static_cast<int32_t>(totalRows) - 1;
      if (next >= static_cast<int32_t>(totalRows)) next = 0;
      wifiManageCursor = static_cast<uint8_t>(next);
      uiForceRedraw = true;
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      if (wifiManageCursor == 0) {
        // Row 0: Independent Wi-Fi Power Switch
        if (wifiFileServer.isActive()) {
          exitWifiTransferMode();
        } else {
          enterWifiTransferMode();
        }
      } else if (wifiManageCursor == 1) {
        // Row 1: Explicit AP Hotspot Mode (Espune-WiFi, 192.168.4.1)
        playerUI.showMessage("正在开启热点", "Espune-WiFi", "192.168.4.1", &activeCover);
        wifiFileServer.startAp();
        playerUI.triggerToast("热点 192.168.4.1");
        pushWifiStatusToBle();
        uiForceRedraw = true;
      } else if (wifiManageCursor - 2U < netCnt) {
        // Rows 2..N: Open Connect / Delete modal (defaults to Connect!)
        wifiForgetTargetSsid = list[wifiManageCursor - 2U].ssid;
        wifiForgetConfirmYes = false;
        wifiForgetConfirmActive = true;
        uiForceRedraw = true;
      }
    } else if (isBackHold) {
      // Leaving Wi-Fi Manage does NOT turn off Wi-Fi!
      switchScreen(AppMode::SystemInfo, -1);
      lastBackActionMs = millis();
    }
    return;
  }

  if (appMode == AppMode::BleDevices) {
    // Handle secondary confirmation modal for forgetting a Bluetooth device
    if (bleForgetConfirmActive) {
      if (ev.detentDelta != 0) {
        // Directional: CW -> right ("删除"), CCW -> left ("取消")
        bleForgetConfirmYes = (ev.detentDelta > 0);
        uiForceRedraw = true;
      }
      if (ev.button == Ec11ButtonEvent::ShortPress) {
        if (bleForgetConfirmYes) {
          if (bleRemote.forgetDeviceByAddr(bleForgetTargetAddr.c_str())) {
            playerUI.triggerToast("已删除蓝牙授权");
          }
        }
        bleForgetConfirmActive = false;
        bleForgetConfirmYes = false;
        bleForgetTargetAddr = "";
        bleForgetTargetName = "";
        uiForceRedraw = true;
      } else if (ev.button == Ec11ButtonEvent::LongPress) {
        bleForgetConfirmActive = false;
        bleForgetConfirmYes = false;
        bleForgetTargetAddr = "";
        bleForgetTargetName = "";
        uiForceRedraw = true;
      }
      return;
    }

    static uint32_t lastBleStepMs = 0;
    BleDeviceView list[BleRemoteService::kMaxTrustedDevices + 2]{};
    const uint8_t devCnt = bleRemote.listManagedDevices(list, 4);
    const uint8_t totalRows = static_cast<uint8_t>(1U + devCnt);
    if (ev.detentDelta != 0 && totalRows > 1U && (now - lastBleStepMs) >= 80UL) {
      lastBleStepMs = now;
      const int32_t step = (ev.detentDelta > 0) ? 1 : -1;
      int32_t next = static_cast<int32_t>(bleDevCursor) + step;
      if (next < 0) next = static_cast<int32_t>(totalRows) - 1;
      if (next >= static_cast<int32_t>(totalRows)) next = 0;
      bleDevCursor = static_cast<uint8_t>(next);
      uiForceRedraw = true;
    }
    if (ev.button == Ec11ButtonEvent::ShortPress) {
      if (bleDevCursor == 0) {
        const bool nextOn = !bleRemote.isEnabled();
        bleRemote.setEnabled(nextOn);
        playerUI.triggerToast(nextOn ? "蓝牙已开启" : "蓝牙已关闭 (省电)");
        uiForceRedraw = true;
      } else if (bleDevCursor - 1U < devCnt) {
        bleForgetTargetAddr = list[bleDevCursor - 1U].addr;
        bleForgetTargetName = list[bleDevCursor - 1U].name;
        bleForgetConfirmYes = false;  // Default focus on "取消" to prevent accidental deletion
        bleForgetConfirmActive = true;
        uiForceRedraw = true;
      }
    } else if (isBackHold) {
      switchScreen(AppMode::SystemInfo, -1);
      lastBackActionMs = millis();
    }
    return;
  }

  // AppMode::Player
  if (ev.pushTurnDelta != 0) {
    pendingSeekSec += ev.pushTurnDelta * 5;
    pendingSeekCommitMs = millis() + kSeekCoalesceMs;
    if (audioEngine.isInitialized()) {
      const PlayerSnapshot snap = audioEngine.snapshot();
      int64_t previewMs = static_cast<int64_t>(snap.positionMs) + static_cast<int64_t>(pendingSeekSec) * 1000LL;
      if (previewMs < 0) previewMs = 0;
      if (snap.durationMs > 1000U && previewMs > static_cast<int64_t>(snap.durationMs - 1000U)) {
        previewMs = static_cast<int64_t>(snap.durationMs - 1000U);
      }
      playerUI.triggerSeekHud(pendingSeekSec, static_cast<uint32_t>(previewMs), snap.durationMs);
    }
  } else if (ev.detentDelta > 0) {
    PlayerSnapshot snap{};
    for (int32_t i = 0; i < ev.detentDelta; ++i) {
      snap = dispatchCommand("[EC11:CW]", CommandType::VolumeUp);
    }
    desiredVolumePct = snap.volumePct;
    saveSettingsToNvs();
    playerUI.triggerVolumeHud(snap.volumePct);
  } else if (ev.detentDelta < 0) {
    PlayerSnapshot snap{};
    for (int32_t i = 0; i < -ev.detentDelta; ++i) {
      snap = dispatchCommand("[EC11:CCW]", CommandType::VolumeDown);
    }
    desiredVolumePct = snap.volumePct;
    saveSettingsToNvs();
    playerUI.triggerVolumeHud(snap.volumePct);
  }

  if (ev.button == Ec11ButtonEvent::ShortPress) {
    const PlayerSnapshot snap = dispatchCommand("[EC11:SHORT]", CommandType::TogglePlayPause);
    playerUI.triggerCoverBounce();
    if (snap.status == PlaybackStatus::Paused && !loadedMetaPath.isEmpty()) {
      const String trackDir = sdLibrary.parentDirOf(loadedMetaPath.c_str());
      savePlaybackToNvs(trackDir.c_str(), loadedMetaPath.c_str(), snap.positionMs);
    }
  } else if (isBackHold) {
    if (sdLibrary.isMounted()) {
      String targetDir = "/";
      if (!loadedMetaPath.isEmpty()) {
        targetDir = sdLibrary.parentDirOf(loadedMetaPath.c_str());
      }
      if (sdLibrary.browserCount() == 0 || strcmp(sdLibrary.currentDir(), targetDir.c_str()) != 0) {
        sdLibrary.listDirectory(targetDir.c_str());
      }
      if (!loadedMetaPath.isEmpty()) {
        for (uint16_t i = 0; i < sdLibrary.browserCount(); ++i) {
          const SdBrowserItem* it = sdLibrary.browserItemAt(i);
          if (it != nullptr && it->fullPath != nullptr &&
              strcmp(it->fullPath, loadedMetaPath.c_str()) == 0) {
            browserCursor = i;
            break;
          }
        }
      }
    }
    switchScreen(AppMode::Browser, -1);
    lastBackActionMs = millis();
  }
}

void pollEc11(uint32_t nowMs) {
  if (ec11Queue != nullptr) {
    Ec11PollResult ev{};
    while (xQueueReceive(ec11Queue, &ev, 0) == pdTRUE) {
      handleEc11Event(ev);
    }
    return;
  }
  const Ec11PollResult ev = ec11Encoder.poll(nowMs);
  if (ev.detentDelta != 0 || ev.pushTurnDelta != 0 || ev.button != Ec11ButtonEvent::None) {
    handleEc11Event(ev);
  }
}

void pushBleStatusNow() {
  if (!bleRemote.isAuthorized()) return;
  PlayerSnapshot snap{};
  if (audioEngine.isInitialized()) {
    snap = audioEngine.snapshot();
  } else {
    snap.status = PlaybackStatus::Paused;
    snap.playMode = desiredPlayMode;
    snap.effect = desiredEffect;
    snap.volumePct = desiredVolumePct;
    snap.trackTitle = "未选择歌曲";
  }
  bleRemote.sendStatus(snap, loadedMetaPath.c_str(),
                       playerUI.userBrightnessPct(), playerUI.maskOpacityPct());
}

void playTrackByPath(const char* fullPath) {
  if (fullPath == nullptr || fullPath[0] == '\0' || !sdLibrary.isMounted()) return;
  String target(fullPath);

  if (audioEngine.isInitialized() && target == loadedMetaPath) {
    const PlayerSnapshot snap = audioEngine.snapshot();
    if (snap.status == PlaybackStatus::Paused) {
      dispatchCommand("[BLE:PLAY]", CommandType::TogglePlayPause);
    }
    switchScreen(AppMode::Player, 1);
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
    return;
  }

  const String dir = sdLibrary.parentDirOf(target.c_str());
  if (!sdLibrary.listDirectory(dir.c_str())) {
    return;
  }
  for (uint16_t i = 0; i < sdLibrary.browserCount(); ++i) {
    const SdBrowserItem* it = sdLibrary.browserItemAt(i);
    if (it != nullptr && !it->isDir && it->fullPath != nullptr && target == it->fullPath) {
      browserCursor = i;
      startPlayingSelectedTrack(*it);
      uiForceRedraw = true;
      pushBleStatusNow();
      return;
    }
  }
}

void setupBleRemote() {
  BleRemoteCallbacks cbs{};
  cbs.onRequestSync = []() {
    pushBleStatusNow();
    pushWifiStatusToBle();
  };
  cbs.onTogglePlayPause = []() {
    if (!audioEngine.isInitialized()) return;
    const PlayerSnapshot snap = dispatchCommand("[BLE:TOGGLE]", CommandType::TogglePlayPause);
    playerUI.triggerCoverBounce();
    if (snap.status == PlaybackStatus::Paused && !loadedMetaPath.isEmpty()) {
      const String dir = sdLibrary.parentDirOf(loadedMetaPath.c_str());
      savePlaybackToNvs(dir.c_str(), loadedMetaPath.c_str(), snap.positionMs);
    }
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onNextTrack = []() {
    if (!audioEngine.isInitialized()) return;
    const PlayerSnapshot snap = dispatchCommand("[BLE:NEXT]", CommandType::NextTrack);
    syncTrackAssets(snap.trackIndex);
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onPrevTrack = []() {
    if (!audioEngine.isInitialized()) return;
    const PlayerSnapshot snap = dispatchCommand("[BLE:PREV]", CommandType::PrevTrack);
    syncTrackAssets(snap.trackIndex);
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSetVolume = [](uint8_t vol) {
    desiredVolumePct = (vol > 100U) ? 100U : vol;
    if (audioEngine.isInitialized()) {
      const PlayerSnapshot snap = dispatchCommand("[BLE:VOL]", CommandType::SetVolume, desiredVolumePct);
      playerUI.triggerVolumeHud(snap.volumePct);
    }
    saveSettingsToNvs();
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSeekToSec = [](uint16_t sec) {
    if (!audioEngine.isInitialized()) return;
    const PlayerSnapshot snap = dispatchCommand("[BLE:SEEK]", CommandType::SeekToSec, sec);
    playerUI.triggerSeekHud(0, static_cast<uint32_t>(sec) * 1000U, snap.durationMs);
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSetEffect = [](uint8_t fxIdx) {
    constexpr uint8_t kCount = static_cast<uint8_t>(AudioEffect::Count);
    if (fxIdx >= kCount) return;
    desiredEffect = static_cast<AudioEffect>(fxIdx);
    effectsCursor = fxIdx;
    if (audioEngine.isInitialized()) {
      dispatchCommand("[BLE:FX]", CommandType::SetEffect, fxIdx);
    }
    saveSettingsToNvs();
    playerUI.triggerToast(audioEffectNameZh(desiredEffect));
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSetPlayMode = [](uint8_t modeIdx) {
    if (modeIdx >= 3U) return;
    desiredPlayMode = static_cast<PlayMode>(modeIdx);
    if (audioEngine.isInitialized()) {
      dispatchCommand("[BLE:MODE]", CommandType::SetPlayMode, modeIdx);
    }
    saveSettingsToNvs();
    playerUI.triggerToast(playModeLabel(desiredPlayMode));
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSetBrightness = [](uint8_t pct) {
    playerUI.setUserBrightnessPct(pct);
    saveSettingsToNvs();
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onSetMaskOpacity = [](uint8_t pct) {
    playerUI.setMaskOpacityPct(pct);
    saveSettingsToNvs();
    noteUserActivity(millis());
    uiForceRedraw = true;
    pushBleStatusNow();
  };
  cbs.onListDir = [](const char* dirPath) {
    const char* target = (dirPath != nullptr && dirPath[0] != '\0') ? dirPath : "/";
    bleRemote.sendDirStart(target);
    uint16_t count = 0;
    sdLibrary.listDirectoryToCallback(
        target,
        [&count](const char* fullPath, const char* name, bool isDir, AudioCodecType codec) {
          bleRemote.sendDirItem(isDir, fullPath, name, audioCodecTag(codec));
          ++count;
          if ((count & 0x03U) == 0U) {
            delay(8);
          }
        });
    bleRemote.sendDirEnd(count);
  };
  cbs.onPlayPath = [](const char* fullPath) {
    playTrackByPath(fullPath);
  };
  cbs.onRequestIndex = []() {
    bleRemote.sendIndexStart();
    uint16_t sent = 0;
    sdLibrary.scanAllTracksToCallback(
        [&sent](const char* fullPath, const char* title, AudioCodecType codec) -> bool {
          if (!bleRemote.isAuthorized()) return false;
          bleRemote.sendIndexTrack(fullPath, title, audioCodecTag(codec));
          ++sent;
          if ((sent & 0x03U) == 0U) {
            delay(10);
          }
          return true;
        });
    bleRemote.sendIndexEnd(sent);
  };
  cbs.onSaveWifi = [](const char* ssid, const char* pass) {
    if (ssid == nullptr || ssid[0] == '\0') return;
    wifiFileServer.addOrUpdateWifi(String(ssid), String(pass != nullptr ? pass : ""));
    bleRemote.sendLine((String("WIFI|SAVED|") + ssid).c_str());
    playerUI.triggerToast("蓝牙配网已保存");
    noteUserActivity(millis());
    uiForceRedraw = true;
  };
  cbs.onStartWifiTransfer = []() {
    bleRemote.sendLine("WIFI|STARTING");
    pendingStartWifiFromBle = true;
  };
  cbs.onStopWifiTransfer = []() {
    pendingStopWifiFromBle = true;
  };
  cbs.onRequestCover = [](const char* reqPath) {
    const String target = (reqPath != nullptr && reqPath[0] != '\0')
                              ? String(reqPath)
                              : loadedMetaPath;
    if (target.isEmpty() || !sdLibrary.isMounted()) {
      bleRemote.sendCoverNone(target.c_str());
      return;
    }

    // 1. Try raw cover image up to 72 KB (fast ~2-8s over BLE, full original quality)
    CoverRawData raw{};
    sdLibrary.lock();
    const bool gotRaw = CoverArt::extractRawCover(target.c_str(), raw, 72U * 1024U);
    sdLibrary.unlock();
    if (gotRaw && raw.data != nullptr && raw.length > 0) {
      bleRemote.startCoverTransfer(target.c_str(), raw.mime, raw.data, raw.length);
      return;
    }
    if (raw.data != nullptr) free(raw.data);

    // 2. Fallback: if raw file was oversized (>72 KB) but activeCover decoded it for current track,
    //    downsample 160x160 RGB565 -> 80x80 RGB565 (12.8 KB, ~1.7s over BLE)
    if (target == loadedMetaPath && activeCover.hasCover() && activeCover.rgb565Pixels() != nullptr) {
      constexpr uint16_t kSmall = 80;
      constexpr uint32_t kBytes = static_cast<uint32_t>(kSmall) * kSmall * 2U;
      uint8_t* buf = static_cast<uint8_t*>(psramFound() ? ps_malloc(kBytes) : malloc(kBytes));
      if (buf != nullptr) {
        const uint16_t* src = activeCover.rgb565Pixels();
        uint16_t* dst = reinterpret_cast<uint16_t*>(buf);
        for (uint16_t y = 0; y < kSmall; ++y) {
          const uint16_t* srcRow = src + static_cast<size_t>(y * 2U) * CoverArt::kSize;
          uint16_t* dstRow = dst + static_cast<size_t>(y) * kSmall;
          for (uint16_t x = 0; x < kSmall; ++x) {
            dstRow[x] = srcRow[x * 2U];
          }
        }
        bleRemote.startCoverTransfer(target.c_str(), "image/x-rgb565-80", buf, kBytes);
        return;
      }
    }

    bleRemote.sendCoverNone(target.c_str());
  };
  cbs.onDeletePath = [](const char* path) {
    if (path == nullptr || path[0] != '/' || strcmp(path, "/") == 0) {
      bleRemote.sendLine("DEL|ERR|/");
      return;
    }
    pauseIfTargetActiveTrack(path);
    const bool ok = sdLibrary.deletePath(path);
    bleRemote.sendLine((String(ok ? "DEL|OK|" : "DEL|ERR|") + path).c_str());
    if (ok) {
      pendingSdReload = true;
    }
  };
  cbs.onRenamePath = [](const char* fromPath, const char* toPath) {
    pauseIfTargetActiveTrack(fromPath);
    const bool ok = sdLibrary.renamePath(fromPath, toPath);
    bleRemote.sendLine((String(ok ? "REN|OK|" : "REN|ERR|") + (ok ? toPath : fromPath)).c_str());
    if (ok) {
      pendingSdReload = true;
    }
  };
  cbs.onCopyPath = [](const char* fromPath, const char* toPath) {
    const bool ok = sdLibrary.copyPath(fromPath, toPath);
    bleRemote.sendLine((String(ok ? "CP|OK|" : "CP|ERR|") + (ok ? toPath : fromPath)).c_str());
    if (ok) {
      pendingSdReload = true;
    }
  };

  bleRemote.setCallbacks(cbs);
  bleRemote.begin("Espune");
}

void renderActiveUi() {
  playerUI.setBleUiState(bleRemote.isAuthorized(), bleRemote.isPendingApproval(), bleAllowSelected,
                         bleRemote.pendingPeerName());
  playerUI.setBleForgetModal(bleForgetConfirmActive, bleForgetConfirmYes,
                             bleForgetTargetAddr.c_str(), bleForgetTargetName.c_str());
  playerUI.setWifiForgetModal(wifiForgetConfirmActive, wifiForgetConfirmYes,
                              wifiForgetTargetSsid.c_str());
  const WifiTransferView wv = wifiFileServer.view();
  PlayerSnapshot snap{};
  if (audioEngine.isInitialized()) {
    snap = audioEngine.snapshot();
    desiredPlayMode = snap.playMode;
    desiredEffect = snap.effect;
    syncTrackAssets(snap.trackIndex);
  } else {
    snap.status = PlaybackStatus::Paused;
    snap.playMode = desiredPlayMode;
    snap.effect = desiredEffect;
    snap.volumePct = AUDIO_DEFAULT_VOLUME;
  }

  switch (appMode) {
    case AppMode::Home:
      playerUI.renderHome(homeCursor, snap, sdLibrary, wv, &activeCover);
      break;
    case AppMode::Browser:
      if (sdLibrary.browserCount() == 0) {
        browserCursor = 0;
      } else if (browserCursor >= sdLibrary.browserCount()) {
        browserCursor = static_cast<uint16_t>(sdLibrary.browserCount() - 1U);
      }
      playerUI.renderBrowser(sdLibrary.currentDir(), sdLibrary.browserItems(),
                             sdLibrary.browserCount(), browserCursor, &activeCover);
      break;
    case AppMode::Player:
      if (pendingSeekSec != 0) {
        int64_t previewMs = static_cast<int64_t>(snap.positionMs) +
                            static_cast<int64_t>(pendingSeekSec) * 1000LL;
        if (previewMs < 0) previewMs = 0;
        if (snap.durationMs > 1000U &&
            previewMs > static_cast<int64_t>(snap.durationMs - 1000U)) {
          previewMs = static_cast<int64_t>(snap.durationMs - 1000U);
        }
        snap.positionMs = static_cast<uint32_t>(previewMs);
      }
      playerUI.renderPlayer(snap, activeTrackCodec(snap), &activeLyrics, &activeCover);
      break;
    case AppMode::Effects:
      playerUI.renderEffects(effectsCursor, snap.effect, &activeCover);
      break;
    case AppMode::SystemInfo: {
      SystemInfoView info{};
      info.cardType = sdLibrary.cardTypeName();
      info.cardSizeMB = sdLibrary.cardSizeMB();
      info.sdFreqHz = sdLibrary.activeFreqHz();
      info.sdMounted = sdLibrary.isMounted();
      info.psramActive = psramFound();
      info.psramTotalMB = static_cast<uint32_t>(ESP.getPsramSize() / (1024UL * 1024UL));
      info.freeHeapKB = static_cast<uint32_t>(ESP.getFreeHeap() / 1024UL);
      info.codecTag = audioCodecTag(activeTrackCodec(snap));
      info.sampleRate = snap.sampleRate;
      info.bitrate = snap.bitrate;
      info.bleTrustedCount = bleRemote.trustedCount();
      info.bleConnectedCount = bleRemote.connectedPeerCount();
      info.bleEnabled = bleRemote.isEnabled();
      info.wifiSavedCount = wifiFileServer.savedWifiCount();
      info.wifiEnabled = wifiFileServer.isActive();
      playerUI.renderSystemInfo(sysCursor, info, &activeCover);
      break;
    }
    case AppMode::BleDevices: {
      BleDeviceView list[BleRemoteService::kMaxTrustedDevices + 2]{};
      const uint8_t cnt = bleRemote.listManagedDevices(list, 4);
      const uint8_t totalRows = static_cast<uint8_t>(1U + cnt);
      if (bleDevCursor >= totalRows) bleDevCursor = totalRows - 1U;
      playerUI.renderBleDevices(bleDevCursor, bleRemote.isEnabled(), list, cnt, &activeCover);
      break;
    }
    case AppMode::WifiManage: {
      WifiSavedView list[WifiFileServer::kMaxSavedWifis]{};
      const uint8_t cnt = wifiFileServer.listSavedWifis(list, 3);
      const uint8_t totalRows = static_cast<uint8_t>(2U + cnt);
      if (wifiManageCursor >= totalRows) wifiManageCursor = totalRows - 1U;
      playerUI.renderWifiManage(wifiManageCursor, wifiFileServer.isActive(),
                                wifiFileServer.view(), list, cnt, &activeCover);
      break;
    }
    case AppMode::Error:
    default:
      break;
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println();
  Serial.println("=== Espune: ESP32-S3 Modern Jelly HiFi Player (7 Codecs + PSRAM Canvas) ===");
  Serial.printf("[MEM] PSRAM=%s (%lu KB) | Internal Heap=%lu KB\n",
                psramFound() ? "OK" : "NONE",
                static_cast<unsigned long>(ESP.getPsramSize() / 1024UL),
                static_cast<unsigned long>(ESP.getFreeHeap() / 1024UL));

  pinMode(BOOT_BTN_PIN, INPUT_PULLUP);

  // Mount TF card BEFORE ST7789 init to avoid SPI inrush interference
  Serial.println("[BOOT] Step 1: Mounting TF card BEFORE ST7789 init...");
  const bool sdPreMounted = sdLibrary.mount();

  if (ec11Encoder.begin()) {
    ec11Queue = xQueueCreate(32, sizeof(Ec11PollResult));
    xTaskCreatePinnedToCore(ec11InputTask, "ec11_in", 2048, nullptr, 5, nullptr, 0);
    Serial.printf("[INIT] EC11 OK 200Hz Task (S1=%d, S2=%d, KEY=%d, invert=%d, pulses/detent=%d)\n",
                  EC11_S1_PIN, EC11_S2_PIN, EC11_KEY_PIN,
                  ENCODER_INVERT_DIR ? 1 : 0, EC11_PULSES_PER_DETENT);
  } else {
    Serial.println("[INIT] EC11 PCNT FAILED!");
  }

  playerUI.begin();
  Serial.printf("[INIT] ST7789 OK (%dx%d, SPI mode=%d, freq=%lu Hz, rot=%d, invert=%d)\n",
                TFT_WIDTH, TFT_HEIGHT, TFT_SPI_MODE,
                static_cast<unsigned long>(TFT_SPI_FREQ), TFT_ROTATION,
                TFT_INVERT ? 1 : 0);

  // Initialize BLE stack BEFORE audioEngine so BT controller gets clean contiguous internal DRAM (38 KB)
  wifiFileServer.loadSavedWifis();
  // Only set flags from httpd task; actual SPI display draw & SD reload happen safely on loopTask!
  wifiFileServer.setUiTickCallback([]() {
    uiForceRedraw = true;
  });
  wifiFileServer.setSdChangedCallback([]() {
    pendingSdReload = true;
  });
  wifiFileServer.setBeforeFileMutateCallback([](const char* path) {
    pauseIfTargetActiveTrack(path);
  });
  wifiFileServer.setTransferStateCallback([](bool active) {
    if (active) {
      if (audioEngine.isInitialized() &&
          audioEngine.snapshot().status == PlaybackStatus::Playing) {
        audioEngine.sendCommand(CommandType::Pause);
        const uint32_t t0 = millis();
        while (audioEngine.snapshot().status == PlaybackStatus::Playing && (millis() - t0) < 120UL) {
          vTaskDelay(pdMS_TO_TICKS(5));
        }
        pausedForWifiTransfer = true;
        Serial.println("[WIFI] Auto-paused playback for full-speed transfer");
      }
      uiForceRedraw = true;
    } else {
      uiForceRedraw = true;
    }
  });
  wifiFileServer.setLinkChangedCallback([]() {
    pendingWifiStatusPush = true;
    uiForceRedraw = true;
  });
  setupBleRemote();

  if (sdPreMounted) {
    sdLibrary.refreshUsedSizeAsync();
    if (restoreLastTrackFromNvs()) {
      const PlayerSnapshot snap = audioEngine.snapshot();
      syncTrackAssets(snap.trackIndex);
      switchScreen(AppMode::Player, 1);
    } else {
      sdLibrary.listDirectory("/");
      printDirectoryToSerial();
      switchScreen(AppMode::Home, 1);
    }
  } else {
    appMode = AppMode::Error;
    char diag[32]{};
    snprintf(diag, sizeof(diag), "CMD0 R1=0x%02X", static_cast<unsigned>(sdLibrary.lastDiagR1()));
    playerUI.showMessage("NO TF CARD", diag, "短按旋钮重试");
  }
  lastUserActivityMs = millis();
  printHelp();
}

void loop() {
  const uint32_t nowMs = millis();
  pollSerial();
  pollBootButton(nowMs);
  pollEc11(nowMs);
  if (wifiFileServer.isActive()) {
    wifiFileServer.poll();
  }
  bleRemote.poll(nowMs);
  if (pendingStartWifiFromBle) {
    pendingStartWifiFromBle = false;
    enterWifiTransferMode();
  }
  if (pendingStopWifiFromBle) {
    pendingStopWifiFromBle = false;
    exitWifiTransferMode();
  }
  if (pendingWifiStatusPush) {
    pendingWifiStatusPush = false;
    pushWifiStatusToBle();
  }
  // Auto-reload TF directory & used space on loopTask after any Wi-Fi/BLE file mutation
  if (pendingSdReload && !(wifiFileServer.isActive() && wifiFileServer.isBusy())) {
    pendingSdReload = false;
    if (sdLibrary.isMounted()) {
      if (!sdLibrary.listDirectory(sdLibrary.currentDir())) {
        sdLibrary.listDirectory("/");
      }
      if (sdLibrary.browserCount() == 0) {
        browserCursor = 0;
      } else if (browserCursor >= sdLibrary.browserCount()) {
        browserCursor = static_cast<uint16_t>(sdLibrary.browserCount() - 1U);
      }
      sdLibrary.refreshUsedSizeAsync();
      uiForceRedraw = true;
    }
  }

  if (bleRemote.consumeJustRequested()) {
    bleAllowSelected = true;
    noteUserActivity(nowMs);
    uiForceRedraw = true;
  }
  if (bleRemote.consumeDevicesDirty()) {
    uiForceRedraw = true;
  }
  if (bleRemote.state() != prevBleState) {
    prevBleState = bleRemote.state();
    uiForceRedraw = true;
  }
  {
    static uint64_t prevUsedMB = UINT64_MAX;
    const uint64_t curUsed = sdLibrary.hasUsedSize() ? sdLibrary.usedSizeMB() : UINT64_MAX;
    if (curUsed != prevUsedMB) {
      prevUsedMB = curUsed;
      uiForceRedraw = true;
    }
  }
  // Pause BLE heartbeat & cover transfer while Wi-Fi is actively transferring files
  // so 2.4GHz RF + SPI SD bandwidth go 100% to Wi-Fi transfer
  const bool wifiBusyNow = wifiFileServer.isActive() && wifiFileServer.isBusy();
  if (wifiBusyNow) {
    wifiResumeAtMs = 0;
    bleRemote.cancelCoverTransfer();
  } else {
    // Gracefully resume playback 1.5s after batch transfer finishes (avoids toggling between multi-file uploads)
    if (pausedForWifiTransfer) {
      if (wifiResumeAtMs == 0) {
        wifiResumeAtMs = nowMs + 1500UL;
      } else if (nowMs >= wifiResumeAtMs) {
        pausedForWifiTransfer = false;
        wifiResumeAtMs = 0;
        if (audioEngine.isInitialized() &&
            audioEngine.snapshot().status == PlaybackStatus::Paused) {
          dispatchCommand("[WIFI:RESUME]", CommandType::Resume);
          uiForceRedraw = true;
          pushBleStatusNow();
        }
      }
    }
    if (bleRemote.isAuthorized()) {
      const bool playingNow = audioEngine.isInitialized() &&
                              audioEngine.snapshot().status == PlaybackStatus::Playing;
      const uint32_t pushIntervalMs = playingNow ? 800UL : 3000UL;
      if ((nowMs - lastBleStatusPushMs) >= pushIntervalMs) {
        lastBleStatusPushMs = nowMs;
        pushBleStatusNow();
      }
    }
  }

  // Power-saving backlight auto-dim after 30s of inactivity (never brighter than user setting)
  const uint32_t idleCheckMs = millis();
  const uint8_t targetDim = (playerUI.userBrightnessPct() < kBacklightDimPct)
                                ? playerUI.userBrightnessPct()
                                : kBacklightDimPct;
  if (idleCheckMs >= lastUserActivityMs &&
      (idleCheckMs - lastUserActivityMs) >= kBacklightDimTimeoutMs &&
      playerUI.brightness() != targetDim) {
    playerUI.setBrightness(targetDim);
  }

  // Periodically persist current track & playback position to NVS (every 10s, wear-safe)
  if (audioEngine.isInitialized() && (nowMs - lastPosSaveMs) >= kPosSaveIntervalMs) {
    lastPosSaveMs = nowMs;
    const PlayerSnapshot snap = audioEngine.snapshot();
    syncTrackAssets(snap.trackIndex);
    if (!loadedMetaPath.isEmpty()) {
      const String trackDir = sdLibrary.parentDirOf(loadedMetaPath.c_str());
      savePlaybackToNvs(trackDir.c_str(), loadedMetaPath.c_str(), snap.positionMs);
    }
  }

  // Commit coalesced seek once knob stops turning for 180ms
  if (pendingSeekSec != 0 && nowMs >= pendingSeekCommitMs) {
    const int32_t sec = pendingSeekSec;
    pendingSeekSec = 0;
    if (audioEngine.isInitialized()) {
      if (sec > 0) {
        dispatchCommand("[EC11:SEEK+]", CommandType::SeekForward, static_cast<uint16_t>(sec));
      } else {
        dispatchCommand("[EC11:SEEK-]", CommandType::SeekBackward, static_cast<uint16_t>(-sec));
      }
      uiForceRedraw = true;
    }
  }

  if (wifiBusyNow) {
    if (uiForceRedraw || (nowMs - lastUiRenderMs) >= 350UL) {
      playerUI.renderWifiBusyScreen(wifiFileServer.view(), &activeCover);
      lastUiRenderMs = nowMs;
      uiForceRedraw = false;
    } else {
      delay(10);
    }
    return;
  }

  if (appMode != AppMode::Error) {
    const bool animating = playerUI.isAnimating();
    if (uiForceRedraw) {
      renderActiveUi();
      lastUiRenderMs = nowMs;
      uiForceRedraw = false;
    } else if (animating) {
      if ((nowMs - lastUiRenderMs) >= UI_REFRESH_MS) {
        renderActiveUi();
        lastUiRenderMs = nowMs;
      }
    } else if (appMode == AppMode::Player) {
      // Smooth lyric/progress updates at ~10 Hz when idle on Player; Core 0 rests 90% of time
      if ((nowMs - lastUiRenderMs) >= 100UL) {
        renderActiveUi();
        lastUiRenderMs = nowMs;
      } else {
        delay(5);
      }
    } else if (appMode == AppMode::Home && audioEngine.isInitialized() &&
               audioEngine.snapshot().status == PlaybackStatus::Playing) {
      // Mini-EQ animation on Home while playing
      if ((nowMs - lastUiRenderMs) >= 100UL) {
        renderActiveUi();
        lastUiRenderMs = nowMs;
      } else {
        delay(5);
      }
    } else {
      // Zero-work static sleep when idle (esp_http_server runs in its own IDF task)
      delay(10);
    }
  } else {
    delay(10);
  }
}
