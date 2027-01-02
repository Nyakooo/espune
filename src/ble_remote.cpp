#include "ble_remote.h"

#include <Preferences.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

BleRemoteService::BleRemoteService() : stream_(1024) {}

void BleRemoteService::loadTrustedFromNvs() {
  trustedCount_ = 0;
  enabled_ = true;
  Preferences prefs;
  if (!prefs.begin("espune_ble", true)) return;
  enabled_ = prefs.getBool("enabled", true);
  const String saved = prefs.getString("trusted", "");
  prefs.end();

  int start = 0;
  while (start < static_cast<int>(saved.length()) && trustedCount_ < kMaxTrustedDevices) {
    int comma = saved.indexOf(',', start);
    if (comma < 0) comma = saved.length();
    String token = saved.substring(start, comma);
    token.trim();
    if (token.length() >= 11 && token.length() < sizeof(trustedAddrs_[0])) {
      strncpy(trustedAddrs_[trustedCount_], token.c_str(), sizeof(trustedAddrs_[0]) - 1U);
      trustedAddrs_[trustedCount_][sizeof(trustedAddrs_[0]) - 1U] = '\0';
      ++trustedCount_;
    }
    start = comma + 1;
  }
  Serial.printf("[BLE] Loaded %u trusted device(s) from NVS\n", static_cast<unsigned>(trustedCount_));
}

void BleRemoteService::saveTrustedToNvs() const {
  String joined;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (i > 0) joined += ',';
    joined += trustedAddrs_[i];
  }
  Preferences prefs;
  if (prefs.begin("espune_ble", false)) {
    prefs.putString("trusted", joined);
    prefs.end();
  }
}

bool BleRemoteService::isTrustedAddr(const char* addr) const {
  if (addr == nullptr || addr[0] == '\0') return false;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedAddrs_[i], addr) == 0) return true;
  }
  return false;
}

void BleRemoteService::addTrustedAddr(const char* addr) {
  if (addr == nullptr || addr[0] == '\0' || isTrustedAddr(addr)) return;
  if (trustedCount_ >= kMaxTrustedDevices) {
    // Evict oldest entry
    for (uint8_t i = 1; i < kMaxTrustedDevices; ++i) {
      memcpy(trustedAddrs_[i - 1], trustedAddrs_[i], sizeof(trustedAddrs_[0]));
    }
    trustedCount_ = kMaxTrustedDevices - 1U;
  }
  strncpy(trustedAddrs_[trustedCount_], addr, sizeof(trustedAddrs_[0]) - 1U);
  trustedAddrs_[trustedCount_][sizeof(trustedAddrs_[0]) - 1U] = '\0';
  ++trustedCount_;
  saveTrustedToNvs();
}

bool BleRemoteService::removeTrustedAddr(const char* addr) {
  if (addr == nullptr || addr[0] == '\0') return false;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedAddrs_[i], addr) == 0) {
      for (uint8_t j = i + 1; j < trustedCount_; ++j) {
        memcpy(trustedAddrs_[j - 1], trustedAddrs_[j], sizeof(trustedAddrs_[0]));
      }
      --trustedCount_;
      trustedAddrs_[trustedCount_][0] = '\0';
      saveTrustedToNvs();
      return true;
    }
  }
  return false;
}

void BleRemoteService::ensureAdvertising() {
  if (!started_ || !enabled_) return;
  if (stream_.peerCount() < kMaxConcurrentPeers) {
    BLEAdvertising adv = BLE.getAdvertising();
    if (!adv.isAdvertising()) {
      adv.start();
    }
  }
}

bool BleRemoteService::begin(const char* deviceName) {
  deviceName_ = (deviceName != nullptr && deviceName[0] != '\0') ? String(deviceName) : String("Espune");
  loadTrustedFromNvs();

  stream_.onConnect([this](const BLEConnInfo& info) {
    const String addr = info.getIdAddress().toString();
    strncpy(incomingAddrBuf_, addr.c_str(), sizeof(incomingAddrBuf_) - 1U);
    incomingAddrBuf_[sizeof(incomingAddrBuf_) - 1U] = '\0';
    incomingHandle_ = info.getHandle();
    hasIncomingConnect_ = true;
    needRestartAdv_ = true;
  });

  stream_.onDisconnect([this](const BLEConnInfo& /*info*/, uint8_t /*reason*/) {
    needRestartAdv_ = true;
  });

  if (!enabled_) {
    started_ = false;
    Serial.println("[BLE] Disabled by saved setting (radio off to save power)");
    return true;
  }

  const BTStatus st = stream_.begin(deviceName_);
  started_ = static_cast<bool>(st);
  if (started_) {
    Serial.printf("[BLE] NimBLE NUS started as \"%s\" (multi-peer advertising enabled)\n",
                  deviceName_.c_str());
  } else {
    Serial.printf("[BLE] Start failed: %s\n", st.toString());
  }
  return started_;
}

void BleRemoteService::setEnabled(bool enabled) {
  if (enabled_ == enabled && (enabled == started_)) return;
  enabled_ = enabled;

  Preferences prefs;
  if (prefs.begin("espune_ble", false)) {
    prefs.putBool("enabled", enabled_);
    prefs.end();
  }

  if (!enabled_) {
    if (started_) {
      stream_.end();
      BLE.end(false);  // Shut down 2.4GHz BLE radio; keep memory so it can be re-enabled anytime
      started_ = false;
    }
    hasIncomingConnect_ = false;
    needRestartAdv_ = false;
    justRequestedUiFlag_ = false;
    state_ = BleConnState::Disconnected;
    rxLineBuf_ = "";
    Serial.println("[BLE] Turned OFF (radio powered down)");
  } else {
    const BTStatus st = stream_.begin(deviceName_);
    started_ = static_cast<bool>(st);
    Serial.printf("[BLE] Turned ON: %s\n", started_ ? "OK" : st.toString());
  }
}

bool BleRemoteService::consumeJustRequested() {
  if (justRequestedUiFlag_) {
    justRequestedUiFlag_ = false;
    return true;
  }
  return false;
}

uint8_t BleRemoteService::connectedPeerCount() const {
  return started_ ? static_cast<uint8_t>(stream_.peerCount()) : 0U;
}

uint8_t BleRemoteService::listManagedDevices(BleDeviceView* outList, uint8_t maxCount) const {
  if (outList == nullptr || maxCount == 0) return 0;

  const auto activePeers = started_ ? stream_.peers() : std::vector<BLEConnInfo>{};
  auto isPeerActive = [&activePeers](const char* addr) -> bool {
    for (const auto& p : activePeers) {
      if (strcasecmp(p.getIdAddress().toString().c_str(), addr) == 0) return true;
    }
    return false;
  };

  uint8_t n = 0;
  // First add all trusted devices
  for (uint8_t i = 0; i < trustedCount_ && n < maxCount; ++i) {
    strncpy(outList[n].addr, trustedAddrs_[i], sizeof(outList[n].addr) - 1U);
    outList[n].addr[sizeof(outList[n].addr) - 1U] = '\0';
    outList[n].connected = isPeerActive(outList[n].addr);
    ++n;
  }
  // Also include any currently connected peer not yet in trusted list
  for (const auto& p : activePeers) {
    if (n >= maxCount) break;
    const String a = p.getIdAddress().toString();
    if (!isTrustedAddr(a.c_str())) {
      strncpy(outList[n].addr, a.c_str(), sizeof(outList[n].addr) - 1U);
      outList[n].addr[sizeof(outList[n].addr) - 1U] = '\0';
      outList[n].connected = true;
      ++n;
    }
  }
  return n;
}

bool BleRemoteService::forgetDeviceByAddr(const char* addr) {
  if (addr == nullptr || addr[0] == '\0') return false;
  bool changed = removeTrustedAddr(addr);

  if (started_) {
    const auto activePeers = stream_.peers();
    BLEServer server = BLE.createServer();
    for (const auto& p : activePeers) {
      if (strcasecmp(p.getIdAddress().toString().c_str(), addr) == 0) {
        const char* denyMsg = "AUTH|DENY\n";
        stream_.writeTo(p, reinterpret_cast<const uint8_t*>(denyMsg), strlen(denyMsg));
        delay(25);
        server.disconnect(p.getHandle());
        changed = true;
      }
    }
    delay(20);
    ensureAdvertising();
  }

  // Re-evaluate connection state
  if (!started_ || !stream_.isConnected()) {
    state_ = BleConnState::Disconnected;
  } else {
    bool anyTrusted = false;
    for (const auto& p : stream_.peers()) {
      if (isTrustedAddr(p.getIdAddress().toString().c_str())) {
        anyTrusted = true;
        break;
      }
    }
    state_ = anyTrusted ? BleConnState::Authorized : BleConnState::Disconnected;
  }

  Serial.printf("[BLE] Forgot device %s (trusted remaining=%u)\n",
                addr, static_cast<unsigned>(trustedCount_));
  return changed;
}

void BleRemoteService::disconnectAllAndAdvertise() {
  if (!started_) return;
  BLEServer server = BLE.createServer();
  for (const auto& p : stream_.peers()) {
    server.disconnect(p.getHandle());
  }
  state_ = BleConnState::Disconnected;
  delay(25);
  ensureAdvertising();
}

String BleRemoteService::sanitizeField(const char* src) {
  if (src == nullptr) return String("");
  String out(src);
  out.replace('|', ' ');
  out.replace('\r', ' ');
  out.replace('\n', ' ');
  return out;
}

void BleRemoteService::sendLine(const char* line) {
  if (!started_ || !enabled_ || !stream_.isConnected() || line == nullptr) return;
  const size_t len = strlen(line);
  if (len == 0) return;

  // Append '\n' into one buffer so short lines go out in a single BLE GATT notification
  // (cuts NimBLE TX mbuf pressure in half and avoids stalling on sleeping peers)
  if (len < 180U) {
    uint8_t pkt[181];
    memcpy(pkt, line, len);
    pkt[len] = '\n';
    stream_.write(pkt, len + 1U);
    return;
  }

  size_t offset = 0;
  while (offset < len && stream_.isConnected()) {
    const size_t chunk = ((len - offset) > 180U) ? 180U : (len - offset);
    stream_.write(reinterpret_cast<const uint8_t*>(line + offset), chunk);
    offset += chunk;
    if (offset < len) {
      delay(4);
    }
  }
  if (stream_.isConnected()) {
    const uint8_t nl = '\n';
    stream_.write(&nl, 1);
  }
}

void BleRemoteService::approveConnection() {
  if (state_ != BleConnState::PendingApproval) return;
  addTrustedAddr(pendingAddr_.c_str());
  state_ = BleConnState::Authorized;
  Serial.printf("[BLE] Approved & saved device %s\n", pendingAddr_.c_str());
  sendLine("AUTH|OK");
  if (callbacks_.onRequestSync) {
    callbacks_.onRequestSync();
  }
  ensureAdvertising();
}

void BleRemoteService::rejectConnection() {
  if (state_ != BleConnState::PendingApproval) return;
  Serial.printf("[BLE] Rejected device %s\n", pendingAddr_.c_str());
  sendLine("AUTH|DENY");
  delay(35);
  if (pendingHandle_ != 0xFFFF) {
    BLE.createServer().disconnect(pendingHandle_);
  }
  pendingHandle_ = 0xFFFF;
  pendingAddr_ = "";

  // If another trusted peer is still connected, keep Authorized; otherwise Disconnected
  bool anyTrusted = false;
  for (const auto& p : stream_.peers()) {
    if (isTrustedAddr(p.getIdAddress().toString().c_str())) {
      anyTrusted = true;
      break;
    }
  }
  state_ = anyTrusted ? BleConnState::Authorized : BleConnState::Disconnected;
  delay(20);
  ensureAdvertising();
}

void BleRemoteService::poll(uint32_t nowMs) {
  if (!started_) return;

  // Keep advertising so a second device (e.g. phone while PC is connected) can ALWAYS discover Espune!
  if (needRestartAdv_) {
    needRestartAdv_ = false;
    ensureAdvertising();
  }

  // Handle newly connected peer
  if (hasIncomingConnect_) {
    hasIncomingConnect_ = false;
    const String addr(incomingAddrBuf_);
    const uint16_t handle = incomingHandle_;

    if (isTrustedAddr(addr.c_str())) {
      state_ = BleConnState::Authorized;
      Serial.printf("[BLE] Auto-authorized trusted device %s\n", addr.c_str());
      sendLine("AUTH|OK");
      if (callbacks_.onRequestSync) callbacks_.onRequestSync();
    } else {
      state_ = BleConnState::PendingApproval;
      pendingSinceMs_ = nowMs;
      pendingHandle_ = handle;
      pendingAddr_ = addr;
      justRequestedUiFlag_ = true;
      Serial.printf("[BLE] New device %s -> waiting for on-screen approval\n", addr.c_str());
      sendLine("AUTH|WAIT");
    }
  }

  const bool connected = stream_.isConnected();
  if (!connected && state_ != BleConnState::Disconnected) {
    Serial.println("[BLE] All peers disconnected");
    state_ = BleConnState::Disconnected;
    justRequestedUiFlag_ = false;
    rxLineBuf_ = "";
    ensureAdvertising();
    return;
  }

  if (state_ == BleConnState::PendingApproval &&
      (nowMs - pendingSinceMs_) >= kApprovalTimeoutMs) {
    Serial.println("[BLE] Approval timed out -> rejecting");
    rejectConnection();
    return;
  }

  while (stream_.available() > 0) {
    const int ch = stream_.read();
    if (ch < 0) break;
    if (ch == '\r') continue;
    if (ch == '\n') {
      if (rxLineBuf_.length() > 0) {
        if (state_ == BleConnState::Authorized) {
          handleCommandLine(rxLineBuf_);
        } else if (state_ == BleConnState::PendingApproval) {
          sendLine("AUTH|WAIT");
        }
        rxLineBuf_ = "";
      }
    } else if (rxLineBuf_.length() < 320U) {
      rxLineBuf_ += static_cast<char>(ch);
    }
  }
}

void BleRemoteService::handleCommandLine(const String& line) {
  if (line == "SYNC") {
    sendLine("AUTH|OK");
    if (callbacks_.onRequestSync) callbacks_.onRequestSync();
  } else if (line == "TOGGLE") {
    if (callbacks_.onTogglePlayPause) callbacks_.onTogglePlayPause();
  } else if (line == "NEXT") {
    if (callbacks_.onNextTrack) callbacks_.onNextTrack();
  } else if (line == "PREV") {
    if (callbacks_.onPrevTrack) callbacks_.onPrevTrack();
  } else if (line.startsWith("VOL:")) {
    const int v = line.substring(4).toInt();
    if (callbacks_.onSetVolume) callbacks_.onSetVolume(static_cast<uint8_t>(constrain(v, 0, 100)));
  } else if (line.startsWith("SEEK:")) {
    const int sec = line.substring(5).toInt();
    if (callbacks_.onSeekToSec && sec >= 0) {
      callbacks_.onSeekToSec(static_cast<uint16_t>(sec));
    }
  } else if (line.startsWith("FX:")) {
    const int fx = line.substring(3).toInt();
    if (callbacks_.onSetEffect && fx >= 0) {
      callbacks_.onSetEffect(static_cast<uint8_t>(fx));
    }
  } else if (line.startsWith("MODE:")) {
    const int m = line.substring(5).toInt();
    if (callbacks_.onSetPlayMode && m >= 0) {
      callbacks_.onSetPlayMode(static_cast<uint8_t>(m));
    }
  } else if (line.startsWith("BRI:")) {
    const int b = line.substring(4).toInt();
    if (callbacks_.onSetBrightness) {
      callbacks_.onSetBrightness(static_cast<uint8_t>(constrain(b, 10, 100)));
    }
  } else if (line.startsWith("MASK:")) {
    const int m = line.substring(5).toInt();
    if (callbacks_.onSetMaskOpacity) {
      callbacks_.onSetMaskOpacity(static_cast<uint8_t>(constrain(m, 20, 90)));
    }
  } else if (line.startsWith("LS:")) {
    const String dir = line.substring(3);
    if (callbacks_.onListDir) callbacks_.onListDir(dir.c_str());
  } else if (line.startsWith("PLAY:")) {
    const String path = line.substring(5);
    if (callbacks_.onPlayPath && path.length() > 0) {
      callbacks_.onPlayPath(path.c_str());
    }
  } else if (line == "IDX") {
    if (callbacks_.onRequestIndex) callbacks_.onRequestIndex();
  }
}

void BleRemoteService::sendStatus(const PlayerSnapshot& snap, const char* trackPath,
                                  uint8_t brightnessPct, uint8_t maskPct) {
  if (state_ != BleConnState::Authorized || !stream_.isConnected()) return;

  const String cleanPath = sanitizeField(trackPath);
  const String cleanTitle = sanitizeField(snap.trackTitle);

  char buf[384];
  snprintf(buf, sizeof(buf),
           "S|%u|%u|%u|%u|%u|%u|%lu|%lu|%u|%u|%lu|%lu|%s|%s",
           (snap.status == PlaybackStatus::Playing) ? 1U : 0U,
           static_cast<unsigned>(snap.volumePct),
           static_cast<unsigned>(snap.effect),
           static_cast<unsigned>(snap.playMode),
           static_cast<unsigned>(brightnessPct),
           static_cast<unsigned>(maskPct),
           static_cast<unsigned long>(snap.positionMs),
           static_cast<unsigned long>(snap.durationMs),
           static_cast<unsigned>(snap.trackIndex),
           static_cast<unsigned>(snap.trackCount),
           static_cast<unsigned long>(snap.sampleRate),
           static_cast<unsigned long>(snap.bitrate),
           cleanPath.c_str(),
           cleanTitle.c_str());
  sendLine(buf);
}

void BleRemoteService::sendDirStart(const char* dirPath) {
  if (state_ != BleConnState::Authorized) return;
  String line = String("L|START|") + sanitizeField(dirPath);
  sendLine(line.c_str());
}

void BleRemoteService::sendDirItem(bool isDir, const char* fullPath, const char* name,
                                   const char* codecTag) {
  if (state_ != BleConnState::Authorized) return;
  String line;
  if (isDir) {
    line = String("L|D|") + sanitizeField(fullPath) + "|" + sanitizeField(name);
  } else {
    line = String("L|F|") + sanitizeField(fullPath) + "|" + sanitizeField(name) + "|" +
           sanitizeField(codecTag);
  }
  sendLine(line.c_str());
}

void BleRemoteService::sendDirEnd(uint16_t count) {
  if (state_ != BleConnState::Authorized) return;
  char buf[32];
  snprintf(buf, sizeof(buf), "L|END|%u", static_cast<unsigned>(count));
  sendLine(buf);
}

void BleRemoteService::sendIndexStart() {
  if (state_ != BleConnState::Authorized) return;
  sendLine("I|START");
}

void BleRemoteService::sendIndexTrack(const char* fullPath, const char* title,
                                      const char* codecTag) {
  if (state_ != BleConnState::Authorized) return;
  String line = String("I|T|") + sanitizeField(fullPath) + "|" + sanitizeField(title) + "|" +
                sanitizeField(codecTag);
  sendLine(line.c_str());
}

void BleRemoteService::sendIndexEnd(uint16_t count) {
  if (state_ != BleConnState::Authorized) return;
  char buf[32];
  snprintf(buf, sizeof(buf), "I|END|%u", static_cast<unsigned>(count));
  sendLine(buf);
}
