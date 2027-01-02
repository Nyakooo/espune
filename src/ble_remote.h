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

struct BleDeviceView {
  char addr[20];
  bool connected;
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
  static constexpr uint8_t kMaxTrustedDevices = 6;
  static constexpr uint8_t kMaxConcurrentPeers = 3;

  BleRemoteService();

  bool begin(const char* deviceName = "Espune");
  void setEnabled(bool enabled);
  bool isEnabled() const { return enabled_; }
  void setCallbacks(const BleRemoteCallbacks& cbs) { callbacks_ = cbs; }

  // Called regularly from loop() on Core 0
  void poll(uint32_t nowMs);

  BleConnState state() const { return state_; }
  bool isPendingApproval() const { return state_ == BleConnState::PendingApproval; }
  bool isAuthorized() const { return state_ == BleConnState::Authorized; }
  bool consumeJustRequested();
  const char* pendingPeerAddr() const { return pendingAddr_.c_str(); }

  void approveConnection();
  void rejectConnection();

  // Trusted & connected devices management (for ESP32 Settings UI)
  uint8_t listManagedDevices(BleDeviceView* outList, uint8_t maxCount) const;
  uint8_t trustedCount() const { return trustedCount_; }
  uint8_t connectedPeerCount() const;
  bool forgetDeviceByAddr(const char* addr);
  void disconnectAllAndAdvertise();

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
  void loadTrustedFromNvs();
  void saveTrustedToNvs() const;
  bool isTrustedAddr(const char* addr) const;
  void addTrustedAddr(const char* addr);
  bool removeTrustedAddr(const char* addr);
  void ensureAdvertising();
  void handleCommandLine(const String& line);

  BLEStream stream_;
  BleRemoteCallbacks callbacks_{};
  String deviceName_ = "Espune";
  bool enabled_ = true;
  bool started_ = false;

  volatile bool hasIncomingConnect_ = false;
  volatile uint16_t incomingHandle_ = 0xFFFF;
  char incomingAddrBuf_[20]{};
  volatile bool needRestartAdv_ = false;

  bool justRequestedUiFlag_ = false;
  BleConnState state_ = BleConnState::Disconnected;
  uint32_t pendingSinceMs_ = 0;
  uint16_t pendingHandle_ = 0xFFFF;
  String pendingAddr_;

  char trustedAddrs_[kMaxTrustedDevices][20]{};
  uint8_t trustedCount_ = 0;

  String rxLineBuf_;
  static constexpr uint32_t kApprovalTimeoutMs = 20000UL;
};
