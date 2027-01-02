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
  char name[28];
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
  std::function<void(const char* ssid, const char* pass)> onSaveWifi;
  std::function<void()> onStartWifiTransfer;
  std::function<void()> onStopWifiTransfer;
  std::function<void(const char* audioPath)> onRequestCover;
  std::function<void(const char* path)> onDeletePath;
  std::function<void(const char* fromPath, const char* toPath)> onRenamePath;
  std::function<void(const char* fromPath, const char* toPath)> onCopyPath;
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
  bool consumeDevicesDirty();
  const char* pendingPeerAddr() const { return pendingAddr_.c_str(); }
  const char* pendingPeerName() const { return pendingName_.c_str(); }

  void approveConnection();
  void rejectConnection();

  // Trusted & connected devices management (for ESP32 Settings UI)
  uint8_t listManagedDevices(BleDeviceView* outList, uint8_t maxCount) const;
  uint8_t trustedCount() const { return trustedCount_; }
  uint8_t connectedPeerCount() const;
  uint16_t rxKBps() const { return rxKBps_; }
  uint16_t txKBps() const { return txKBps_; }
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

  // Non-blocking chunked cover transfer over BLE (takes ownership of ownedBuf and frees it)
  void startCoverTransfer(const char* audioPath, const char* mime,
                          uint8_t* ownedBuf, uint32_t length);
  void sendCoverNone(const char* audioPath);
  void cancelCoverTransfer();

 private:
  static String sanitizeField(const char* src);
  void loadTrustedFromNvs();
  void saveTrustedToNvs() const;
  bool isTrustedAddr(const char* addr) const;
  void addTrustedAddr(const char* addr, const char* name = nullptr);
  bool updateTrustedName(const char* addr, const char* name, bool onlyIfEmpty = false);
  const char* findTrustedName(const char* addr) const;
  bool removeTrustedAddr(const char* addr);
  void handleHelloName(const String& rawName, bool forceOverwrite);
  void queryPeerGapName(uint16_t connHandle, const String& addr);
  static String sanitizePeerName(const char* raw);
  void ensureAdvertising();
  void handleCommandLine(const String& line);
  void pumpCoverTransfer(uint32_t nowMs);
  void updateTrafficRates(uint32_t nowMs);

  BLEStream stream_;
  BleRemoteCallbacks callbacks_{};
  String deviceName_ = "Espune";
  bool enabled_ = true;
  bool started_ = false;

  mutable portMUX_TYPE connMux_ = portMUX_INITIALIZER_UNLOCKED;
  volatile bool hasIncomingConnect_ = false;
  volatile uint16_t incomingHandle_ = 0xFFFF;
  char incomingAddrBuf_[20]{};
  volatile bool needRestartAdv_ = false;

  // Async BLE GAP 0x2A00 Device Name read (reads peer's real OS Bluetooth name)
  bool gapQueryPending_ = false;
  uint16_t gapQueryHandle_ = 0xFFFF;
  uint32_t gapQueryAtMs_ = 0;
  char gapQueryAddr_[20]{};
  volatile bool hasGapNameResult_ = false;
  char gapResultAddr_[20]{};
  char gapResultName_[28]{};

  bool justRequestedUiFlag_ = false;
  bool devicesDirtyFlag_ = false;
  BleConnState state_ = BleConnState::Disconnected;
  uint32_t pendingSinceMs_ = 0;
  uint16_t pendingHandle_ = 0xFFFF;
  String pendingAddr_;
  String pendingName_;
  String lastPeerAddr_;

  struct TrustedBleDevice {
    char addr[20];
    char name[28];
  };
  TrustedBleDevice trustedDevices_[kMaxTrustedDevices]{};
  uint8_t trustedCount_ = 0;

  String rxLineBuf_;
  static constexpr uint32_t kApprovalTimeoutMs = 20000UL;

  // Non-blocking BLE cover transfer state
  uint8_t* coverBuf_ = nullptr;
  uint32_t coverLen_ = 0;
  uint32_t coverOffset_ = 0;
  uint32_t lastCoverChunkMs_ = 0;
  String coverPath_;

  // BLE traffic rate metering (KB/s)
  uint32_t rateWindowStartMs_ = 0;
  uint32_t rxWindowBytes_ = 0;
  uint32_t txWindowBytes_ = 0;
  uint16_t rxKBps_ = 0;
  uint16_t txKBps_ = 0;
  uint32_t lastTrafficMs_ = 0;
};
