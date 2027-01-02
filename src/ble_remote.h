#pragma once

#include <Arduino.h>
#include <BLE.h>
#include <functional>
#include <stdint.h>

#include "player_state.h"

enum class BleConnState : uint8_t {
  Disconnected = 0,
  PendingApproval,
  Authorized,
};

struct BleRemoteCallbacks {
  std::function<void()> onTogglePlayPause;
  std::function<void()> onNextTrack;
  std::function<void()> onPrevTrack;
  std::function<void(uint8_t)> onSetVolume;
  std::function<void(uint16_t)> onSeekToSec;
  std::function<void(uint8_t)> onSetEffect;
  std::function<void(uint8_t)> onSetPlayMode;
  std::function<void(uint8_t)> onSetBrightness;
  std::function<void(uint8_t)> onSetMaskOpacity;
  std::function<void(const char*)> onListDir;
  std::function<void(const char*)> onPlayPath;
  std::function<void()> onRequestIndex;
  std::function<void()> onRequestSync;
};

class BleRemoteService {
 public:
  BleRemoteService();

  bool begin(const char* deviceName = "Espune");
  void setCallbacks(const BleRemoteCallbacks& cbs) { callbacks_ = cbs; }

  // Called regularly from loop() on Core 0
  void poll(uint32_t nowMs);

  BleConnState state() const { return state_; }
  bool isPendingApproval() const { return state_ == BleConnState::PendingApproval; }
  bool isAuthorized() const { return state_ == BleConnState::Authorized; }
  bool consumeJustRequested();

  void approveConnection();
  void rejectConnection();

  void sendLine(const char* line);
  void sendStatus(const PlayerSnapshot& snap, const char* trackPath,
                  uint8_t brightnessPct, uint8_t maskPct);
  void sendDirStart(const char* dirPath);
  void sendDirItem(bool isDir, const char* fullPath, const char* name, const char* codecTag);
  void sendDirEnd(uint16_t count);
  void sendIndexStart();
  void sendIndexTrack(const char* fullPath, const char* title, const char* codecTag);
  void sendIndexEnd(uint16_t count);

 private:
  static String sanitizeField(const char* src);
  void handleCommandLine(const String& line);
  void restartAdvertisingAfterReject();

  BLEStream stream_;
  BleRemoteCallbacks callbacks_{};
  String deviceName_ = "Espune";
  bool started_ = false;

  volatile bool rawConnected_ = false;
  volatile bool justConnectedFlag_ = false;
  bool justRequestedUiFlag_ = false;
  BleConnState state_ = BleConnState::Disconnected;
  uint32_t pendingSinceMs_ = 0;

  String rxLineBuf_;
  static constexpr uint32_t kApprovalTimeoutMs = 20000UL;
};
