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
bool bleAllowSelected = true;
bool bleForgetConfirmActive = false;
bool bleForgetConfirmYes = false;
String bleForgetTargetAddr;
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
constexpr uint32_t kBackRepeatCooldownMs = 550UL;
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
      constexpr int32_t kSysCount = 4;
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
      } else {
        mountAndOpenHome();
      }
    } else if (isBackHold) {
      switchScreen(AppMode::Home, -1);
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
        uiForceRedraw = true;
      } else if (ev.button == Ec11ButtonEvent::LongPress) {
        bleForgetConfirmActive = false;
        bleForgetConfirmYes = false;
        bleForgetTargetAddr = "";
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
  cbs.onRequestSync = []() { pushBleStatusNow(); };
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

  bleRemote.setCallbacks(cbs);
  bleRemote.begin("Espune");
}

void renderActiveUi() {
  playerUI.setBleUiState(bleRemote.isAuthorized(), bleRemote.isPendingApproval(), bleAllowSelected);
  playerUI.setBleForgetModal(bleForgetConfirmActive, bleForgetConfirmYes,
                             bleForgetTargetAddr.c_str());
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
      playerUI.renderHome(homeCursor, snap, sdLibrary, &activeCover);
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

  if (sdPreMounted) {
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
  setupBleRemote();
  printHelp();
}

void loop() {
  const uint32_t nowMs = millis();
  pollSerial();
  pollBootButton(nowMs);
  pollEc11(nowMs);
  bleRemote.poll(nowMs);

  if (bleRemote.consumeJustRequested()) {
    bleAllowSelected = true;
    noteUserActivity(nowMs);
    uiForceRedraw = true;
  }
  if (bleRemote.state() != prevBleState) {
    prevBleState = bleRemote.state();
    uiForceRedraw = true;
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
      // Zero-work static sleep: 0% PSRAM/SPI traffic while screen is still!
      delay(10);
    }
  } else {
    delay(10);
  }
}
