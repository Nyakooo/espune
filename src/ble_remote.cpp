#include "ble_remote.h"

#include <Preferences.h>
#include <host/ble_hs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

BleRemoteService::BleRemoteService() : stream_(1024) {}

void BleRemoteService::loadTrustedFromNvs() {
  trustedCount_ = 0;
  memset(trustedDevices_, 0, sizeof(trustedDevices_));
  enabled_ = true;
  Preferences prefs;
  if (!prefs.begin("espune_ble", true)) return;
  enabled_ = prefs.getBool("enabled", true);

  const uint8_t cnt = prefs.getUChar("tcnt", 0xFF);
  if (cnt != 0xFF) {
    const uint8_t n = (cnt > kMaxTrustedDevices) ? kMaxTrustedDevices : cnt;
    for (uint8_t i = 0; i < n; ++i) {
      char ka[8], kn[8];
      snprintf(ka, sizeof(ka), "ta%u", static_cast<unsigned>(i));
      snprintf(kn, sizeof(kn), "tn%u", static_cast<unsigned>(i));
      const String a = prefs.getString(ka, "");
      const String nm = prefs.getString(kn, "");
      if (a.length() >= 11 && a.length() < sizeof(trustedDevices_[0].addr)) {
        snprintf(trustedDevices_[trustedCount_].addr, sizeof(trustedDevices_[0].addr), "%s", a.c_str());
        snprintf(trustedDevices_[trustedCount_].name, sizeof(trustedDevices_[0].name), "%s", nm.c_str());
        ++trustedCount_;
      }
    }
    prefs.end();
    Serial.printf("[BLE] Loaded %u trusted device(s) from NVS\n", static_cast<unsigned>(trustedCount_));
    return;
  }

  // Migrate legacy comma-separated MAC list if present
  const String saved = prefs.getString("trusted", "");
  prefs.end();

  int start = 0;
  while (start < static_cast<int>(saved.length()) && trustedCount_ < kMaxTrustedDevices) {
    int comma = saved.indexOf(',', start);
    if (comma < 0) comma = saved.length();
    String token = saved.substring(start, comma);
    token.trim();
    if (token.length() >= 11 && token.length() < sizeof(trustedDevices_[0].addr)) {
      snprintf(trustedDevices_[trustedCount_].addr, sizeof(trustedDevices_[0].addr), "%s", token.c_str());
      trustedDevices_[trustedCount_].name[0] = '\0';
      ++trustedCount_;
    }
    start = comma + 1;
  }
  Serial.printf("[BLE] Migrated %u trusted device(s) from NVS\n", static_cast<unsigned>(trustedCount_));
}

void BleRemoteService::saveTrustedToNvs() const {
  Preferences prefs;
  if (!prefs.begin("espune_ble", false)) return;
  prefs.putUChar("tcnt", trustedCount_);
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    char ka[8], kn[8];
    snprintf(ka, sizeof(ka), "ta%u", static_cast<unsigned>(i));
    snprintf(kn, sizeof(kn), "tn%u", static_cast<unsigned>(i));
    prefs.putString(ka, trustedDevices_[i].addr);
    prefs.putString(kn, trustedDevices_[i].name);
  }
  prefs.end();
}

bool BleRemoteService::isTrustedAddr(const char* addr) const {
  if (addr == nullptr || addr[0] == '\0') return false;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedDevices_[i].addr, addr) == 0) return true;
  }
  return false;
}

const char* BleRemoteService::findTrustedName(const char* addr) const {
  if (addr == nullptr || addr[0] == '\0') return "";
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedDevices_[i].addr, addr) == 0) {
      return trustedDevices_[i].name;
    }
  }
  return "";
}

bool BleRemoteService::updateTrustedName(const char* addr, const char* name, bool onlyIfEmpty) {
  if (addr == nullptr || addr[0] == '\0' || name == nullptr || name[0] == '\0') return false;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedDevices_[i].addr, addr) == 0) {
      if (onlyIfEmpty && trustedDevices_[i].name[0] != '\0') {
        return false;
      }
      if (strcmp(trustedDevices_[i].name, name) != 0) {
        snprintf(trustedDevices_[i].name, sizeof(trustedDevices_[0].name), "%s", name);
        saveTrustedToNvs();
        devicesDirtyFlag_ = true;
        Serial.printf("[BLE] Saved device name \"%s\" for %s\n", trustedDevices_[i].name, addr);
        return true;
      }
      return false;
    }
  }
  return false;
}

void BleRemoteService::addTrustedAddr(const char* addr, const char* name) {
  if (addr == nullptr || addr[0] == '\0') return;
  if (isTrustedAddr(addr)) {
    if (name != nullptr && name[0] != '\0') {
      updateTrustedName(addr, name);
    }
    return;
  }
  if (trustedCount_ >= kMaxTrustedDevices) {
    // Evict oldest entry
    for (uint8_t i = 1; i < kMaxTrustedDevices; ++i) {
      trustedDevices_[i - 1] = trustedDevices_[i];
    }
    trustedCount_ = kMaxTrustedDevices - 1U;
  }
  snprintf(trustedDevices_[trustedCount_].addr, sizeof(trustedDevices_[0].addr), "%s", addr);
  snprintf(trustedDevices_[trustedCount_].name, sizeof(trustedDevices_[0].name), "%s",
           (name != nullptr) ? name : "");
  ++trustedCount_;
  saveTrustedToNvs();
  devicesDirtyFlag_ = true;
}

bool BleRemoteService::removeTrustedAddr(const char* addr) {
  if (addr == nullptr || addr[0] == '\0') return false;
  for (uint8_t i = 0; i < trustedCount_; ++i) {
    if (strcasecmp(trustedDevices_[i].addr, addr) == 0) {
      for (uint8_t j = i + 1; j < trustedCount_; ++j) {
        trustedDevices_[j - 1] = trustedDevices_[j];
      }
      --trustedCount_;
      memset(&trustedDevices_[trustedCount_], 0, sizeof(TrustedBleDevice));
      saveTrustedToNvs();
      devicesDirtyFlag_ = true;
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
    if (!enabled_) return;
    const String addr = info.getIdAddress().toString();
    portENTER_CRITICAL(&connMux_);
    strncpy(incomingAddrBuf_, addr.c_str(), sizeof(incomingAddrBuf_) - 1U);
    incomingAddrBuf_[sizeof(incomingAddrBuf_) - 1U] = '\0';
    incomingHandle_ = info.getHandle();
    hasIncomingConnect_ = true;
    needRestartAdv_ = true;
    portEXIT_CRITICAL(&connMux_);
  });

  stream_.onDisconnect([this](const BLEConnInfo& /*info*/, uint8_t /*reason*/) {
    if (enabled_) {
      portENTER_CRITICAL(&connMux_);
      needRestartAdv_ = true;
      portEXIT_CRITICAL(&connMux_);
    }
  });

  // Always initialize BLE stack once at boot (when contiguous internal DRAM is clean)
  // so toggling BLE ON/OFF at runtime only pauses/resumes advertising and never crashes!
  const BTStatus st = stream_.begin(deviceName_);
  started_ = static_cast<bool>(st);
  if (started_) {
    if (!enabled_) {
      BLEAdvertising adv = BLE.getAdvertising();
      if (adv.isAdvertising()) {
        adv.stop();
      }
      Serial.println("[BLE] Stack ready; advertising paused (saved OFF)");
    } else {
      Serial.printf("[BLE] NimBLE NUS started as \"%s\" (multi-peer advertising enabled)\n",
                    deviceName_.c_str());
    }
  } else {
    Serial.printf("[BLE] Start failed: %s\n", st.toString());
  }
  return started_;
}

void BleRemoteService::setEnabled(bool enabled) {
  if (enabled_ == enabled && (!enabled || started_)) return;
  enabled_ = enabled;

  Preferences prefs;
  if (prefs.begin("espune_ble", false)) {
    prefs.putBool("enabled", enabled_);
    prefs.end();
  }

  if (!enabled_) {
    cancelCoverTransfer();
    if (started_) {
      // Stop advertising & disconnect peers without tearing down NimBLE host
      // (avoids ESP-IDF NimBLE re-init panic while keeping RF duty cycle at 0%)
      BLEAdvertising adv = BLE.getAdvertising();
      if (adv.isAdvertising()) {
        adv.stop();
      }
      const auto activePeers = stream_.peers();
      if (!activePeers.empty()) {
        BLEServer srv = BLE.createServer();
        for (const auto& p : activePeers) {
          srv.disconnect(p.getHandle());
        }
      }
    }
    hasIncomingConnect_ = false;
    needRestartAdv_ = false;
    justRequestedUiFlag_ = false;
    state_ = BleConnState::Disconnected;
    rxLineBuf_ = "";
    rxKBps_ = 0;
    txKBps_ = 0;
    Serial.println("[BLE] Turned OFF (advertising stopped, peers disconnected)");
  } else {
    if (!started_) {
      const BTStatus st = stream_.begin(deviceName_);
      started_ = static_cast<bool>(st);
      Serial.printf("[BLE] Turned ON (init): %s\n", started_ ? "OK" : st.toString());
    } else {
      ensureAdvertising();
      Serial.println("[BLE] Turned ON (advertising resumed)");
    }
  }
}

bool BleRemoteService::consumeJustRequested() {
  if (justRequestedUiFlag_) {
    justRequestedUiFlag_ = false;
    return true;
  }
  return false;
}

bool BleRemoteService::consumeDevicesDirty() {
  if (devicesDirtyFlag_) {
    devicesDirtyFlag_ = false;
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
    snprintf(outList[n].addr, sizeof(outList[n].addr), "%s", trustedDevices_[i].addr);
    snprintf(outList[n].name, sizeof(outList[n].name), "%s", trustedDevices_[i].name);
    outList[n].connected = isPeerActive(outList[n].addr);
    ++n;
  }
  // Also include any currently connected peer not yet in trusted list
  for (const auto& p : activePeers) {
    if (n >= maxCount) break;
    const String a = p.getIdAddress().toString();
    if (!isTrustedAddr(a.c_str())) {
      snprintf(outList[n].addr, sizeof(outList[n].addr), "%s", a.c_str());
      if (a == pendingAddr_ && !pendingName_.isEmpty()) {
        snprintf(outList[n].name, sizeof(outList[n].name), "%s", pendingName_.c_str());
      } else {
        outList[n].name[0] = '\0';
      }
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
    txWindowBytes_ += static_cast<uint32_t>(len + 1U);
    lastTrafficMs_ = millis();
    return;
  }

  size_t offset = 0;
  while (offset < len && stream_.isConnected()) {
    const size_t chunk = ((len - offset) > 180U) ? 180U : (len - offset);
    stream_.write(reinterpret_cast<const uint8_t*>(line + offset), chunk);
    txWindowBytes_ += static_cast<uint32_t>(chunk);
    offset += chunk;
    if (offset < len) {
      delay(4);
    }
  }
  if (stream_.isConnected()) {
    const uint8_t nl = '\n';
    stream_.write(&nl, 1);
    txWindowBytes_ += 1U;
  }
  lastTrafficMs_ = millis();
}

void BleRemoteService::approveConnection() {
  if (state_ != BleConnState::PendingApproval) return;
  addTrustedAddr(pendingAddr_.c_str(), pendingName_.c_str());
  lastPeerAddr_ = pendingAddr_;
  state_ = BleConnState::Authorized;
  Serial.printf("[BLE] Approved & saved device %s (\"%s\")\n",
                pendingAddr_.c_str(), pendingName_.c_str());
  pendingName_ = "";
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
  pendingName_ = "";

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
  if (!started_ || !enabled_) return;

  // Keep advertising so a second device (e.g. phone while PC is connected) can ALWAYS discover Espune!
  bool doRestartAdv = false;
  bool gotConnect = false;
  char connAddrCopy[20]{};
  uint16_t connHandleCopy = 0xFFFF;
  portENTER_CRITICAL(&connMux_);
  if (needRestartAdv_) {
    needRestartAdv_ = false;
    doRestartAdv = true;
  }
  if (hasIncomingConnect_) {
    hasIncomingConnect_ = false;
    gotConnect = true;
    memcpy(connAddrCopy, incomingAddrBuf_, sizeof(connAddrCopy));
    connHandleCopy = incomingHandle_;
  }
  portEXIT_CRITICAL(&connMux_);

  if (doRestartAdv) {
    ensureAdvertising();
  }

  // Handle newly connected peer
  if (gotConnect) {
    const String addr(connAddrCopy);
    const uint16_t handle = connHandleCopy;
    lastPeerAddr_ = addr;

    // Schedule real OS Bluetooth Device Name read via standard GAP 0x2A00
    gapQueryPending_ = true;
    gapQueryHandle_ = handle;
    gapQueryAtMs_ = nowMs + 300UL;
    snprintf(gapQueryAddr_, sizeof(gapQueryAddr_), "%s", addr.c_str());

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
      pendingName_ = "";
      justRequestedUiFlag_ = true;
      Serial.printf("[BLE] New device %s -> waiting for on-screen approval\n", addr.c_str());
      sendLine("AUTH|WAIT");
    }
  }

  // Trigger deferred GAP 0x2A00 Device Name read once link settles
  if (gapQueryPending_ && nowMs >= gapQueryAtMs_) {
    gapQueryPending_ = false;
    if (stream_.isConnected() && gapQueryHandle_ != 0xFFFF) {
      queryPeerGapName(gapQueryHandle_, String(gapQueryAddr_));
    }
  }

  // Apply async GAP 0x2A00 Device Name result received on NimBLE host task
  {
    bool gotGapName = false;
    char gAddr[20]{};
    char gName[28]{};
    portENTER_CRITICAL(&connMux_);
    if (hasGapNameResult_) {
      hasGapNameResult_ = false;
      gotGapName = true;
      memcpy(gAddr, gapResultAddr_, sizeof(gAddr));
      memcpy(gName, gapResultName_, sizeof(gName));
    }
    portEXIT_CRITICAL(&connMux_);
    if (gotGapName) {
      const String clean = sanitizePeerName(gName);
      if (!clean.isEmpty()) {
        Serial.printf("[BLE] GAP 0x2A00 peer name: \"%s\" (%s)\n", clean.c_str(), gAddr);
        if (state_ == BleConnState::PendingApproval && strcasecmp(pendingAddr_.c_str(), gAddr) == 0) {
          pendingName_ = clean;
          devicesDirtyFlag_ = true;
        }
        if (isTrustedAddr(gAddr)) {
          updateTrustedName(gAddr, clean.c_str(), false);
        }
      }
    }
  }

  const bool connected = stream_.isConnected();
  if (!connected && state_ != BleConnState::Disconnected) {
    Serial.println("[BLE] All peers disconnected");
    cancelCoverTransfer();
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
    ++rxWindowBytes_;
    lastTrafficMs_ = nowMs;
    if (ch == '\r') continue;
    if (ch == '\n') {
      if (rxLineBuf_.length() > 0) {
        if (rxLineBuf_.startsWith("HELLO:")) {
          handleHelloName(rxLineBuf_.substring(6), false);
        } else if (rxLineBuf_.startsWith("SETNAME:")) {
          handleHelloName(rxLineBuf_.substring(8), true);
        } else if (state_ == BleConnState::Authorized) {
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

  pumpCoverTransfer(nowMs);
  updateTrafficRates(nowMs);
}

void BleRemoteService::updateTrafficRates(uint32_t nowMs) {
  if (rateWindowStartMs_ == 0) {
    rateWindowStartMs_ = nowMs;
    return;
  }
  const uint32_t elapsed = nowMs - rateWindowStartMs_;
  if (elapsed >= 450UL) {
    rxKBps_ = static_cast<uint16_t>((rxWindowBytes_ * 1000ULL) / (elapsed * 1024ULL));
    txKBps_ = static_cast<uint16_t>((txWindowBytes_ * 1000ULL) / (elapsed * 1024ULL));
    if (rxWindowBytes_ > 0 && rxKBps_ == 0) rxKBps_ = 1;
    if (txWindowBytes_ > 0 && txKBps_ == 0) txKBps_ = 1;
    rxWindowBytes_ = 0;
    txWindowBytes_ = 0;
    rateWindowStartMs_ = nowMs;
  } else if (lastTrafficMs_ > 0 && (nowMs - lastTrafficMs_) >= 1200UL) {
    rxKBps_ = 0;
    txKBps_ = 0;
  }
}

String BleRemoteService::sanitizePeerName(const char* raw) {
  String clean = sanitizeField(raw);
  clean.trim();
  if (clean.length() > 26U) {
    size_t cut = 26U;
    while (cut > 0 && (static_cast<uint8_t>(clean[cut]) & 0xC0U) == 0x80U) {
      --cut;
    }
    clean = clean.substring(0, cut);
  }
  return clean;
}

void BleRemoteService::queryPeerGapName(uint16_t connHandle, const String& addr) {
  portENTER_CRITICAL(&connMux_);
  snprintf(gapQueryAddr_, sizeof(gapQueryAddr_), "%s", addr.c_str());
  portEXIT_CRITICAL(&connMux_);

  static const ble_uuid16_t kGapDeviceNameUuid = BLE_UUID16_INIT(0x2A00);
  const int rc = ble_gattc_read_by_uuid(
      connHandle, 1, 0xFFFF, &kGapDeviceNameUuid.u,
      [](uint16_t /*ch*/, const struct ble_gatt_error* error,
         struct ble_gatt_attr* attr, void* arg) -> int {
        auto* self = static_cast<BleRemoteService*>(arg);
        if (self == nullptr) return 0;
        if (error != nullptr && error->status == 0 && attr != nullptr && attr->om != nullptr) {
          const uint16_t totalLen = OS_MBUF_PKTLEN(attr->om);
          if (totalLen > 0) {
            char tmp[28]{};
            const uint16_t copyLen = (totalLen < sizeof(tmp) - 1U) ? totalLen : (sizeof(tmp) - 1U);
            if (os_mbuf_copydata(attr->om, 0, copyLen, tmp) == 0) {
              tmp[copyLen] = '\0';
              portENTER_CRITICAL(&self->connMux_);
              snprintf(self->gapResultAddr_, sizeof(self->gapResultAddr_), "%s", self->gapQueryAddr_);
              snprintf(self->gapResultName_, sizeof(self->gapResultName_), "%s", tmp);
              self->hasGapNameResult_ = true;
              portEXIT_CRITICAL(&self->connMux_);
            }
          }
          return 1;
        }
        return 0;
      },
      this);
  if (rc != 0) {
    Serial.printf("[BLE] GAP 0x2A00 read request rc=%d\n", rc);
  }
}

void BleRemoteService::handleHelloName(const String& rawName, bool forceOverwrite) {
  const String clean = sanitizePeerName(rawName.c_str());
  if (clean.isEmpty()) return;

  if (state_ == BleConnState::PendingApproval) {
    if (forceOverwrite || pendingName_.isEmpty()) {
      pendingName_ = clean;
      devicesDirtyFlag_ = true;
      Serial.printf("[BLE] Pending peer fallback name \"%s\" (%s)\n",
                    pendingName_.c_str(), pendingAddr_.c_str());
    }
    sendLine((String("HELLO|OK|") + clean).c_str());
    return;
  }

  if (state_ == BleConnState::Authorized) {
    String targetAddr = lastPeerAddr_;
    if (targetAddr.isEmpty() || !isTrustedAddr(targetAddr.c_str())) {
      const auto peers = stream_.peers();
      if (peers.size() == 1U) {
        targetAddr = peers[0].getIdAddress().toString();
      }
    }
    if (!targetAddr.isEmpty() && isTrustedAddr(targetAddr.c_str())) {
      updateTrustedName(targetAddr.c_str(), clean.c_str(), !forceOverwrite);
      sendLine((String("HELLO|OK|") + clean).c_str());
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
  } else if (line.startsWith("WIFICFG:")) {
    const String payload = line.substring(8);
    const int sep = payload.indexOf('|');
    if (sep > 0 && callbacks_.onSaveWifi) {
      const String ssid = payload.substring(0, sep);
      const String pass = payload.substring(sep + 1);
      callbacks_.onSaveWifi(ssid.c_str(), pass.c_str());
    }
  } else if (line == "WIFION") {
    if (callbacks_.onStartWifiTransfer) callbacks_.onStartWifiTransfer();
  } else if (line == "WIFIOFF") {
    if (callbacks_.onStopWifiTransfer) callbacks_.onStopWifiTransfer();
  } else if (line == "COVER") {
    if (callbacks_.onRequestCover) callbacks_.onRequestCover("");
  } else if (line.startsWith("COVER:")) {
    const String path = line.substring(6);
    if (callbacks_.onRequestCover) callbacks_.onRequestCover(path.c_str());
  } else if (line.startsWith("DEL:")) {
    const String path = line.substring(4);
    if (callbacks_.onDeletePath && path.length() > 1) {
      callbacks_.onDeletePath(path.c_str());
    }
  } else if (line.startsWith("REN:")) {
    const String payload = line.substring(4);
    const int sep = payload.indexOf('|');
    if (sep > 1 && callbacks_.onRenamePath) {
      const String from = payload.substring(0, sep);
      const String to = payload.substring(sep + 1);
      if (to.length() > 1) callbacks_.onRenamePath(from.c_str(), to.c_str());
    }
  } else if (line.startsWith("CP:")) {
    const String payload = line.substring(3);
    const int sep = payload.indexOf('|');
    if (sep > 1 && callbacks_.onCopyPath) {
      const String from = payload.substring(0, sep);
      const String to = payload.substring(sep + 1);
      if (to.length() > 1) callbacks_.onCopyPath(from.c_str(), to.c_str());
    }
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

void BleRemoteService::cancelCoverTransfer() {
  if (coverBuf_ != nullptr) {
    free(coverBuf_);
    coverBuf_ = nullptr;
  }
  coverLen_ = 0;
  coverOffset_ = 0;
  coverPath_ = "";
}

void BleRemoteService::sendCoverNone(const char* audioPath) {
  cancelCoverTransfer();
  if (state_ != BleConnState::Authorized || !stream_.isConnected()) return;
  String line = String("COV|NONE|") + sanitizeField(audioPath);
  sendLine(line.c_str());
}

void BleRemoteService::startCoverTransfer(const char* audioPath, const char* mime,
                                          uint8_t* ownedBuf, uint32_t length) {
  cancelCoverTransfer();
  if (ownedBuf == nullptr || length == 0 ||
      state_ != BleConnState::Authorized || !stream_.isConnected()) {
    if (ownedBuf != nullptr) free(ownedBuf);
    return;
  }
  coverBuf_ = ownedBuf;
  coverLen_ = length;
  coverOffset_ = 0;
  coverPath_ = sanitizeField(audioPath);
  lastCoverChunkMs_ = millis();

  char hdr[320];
  snprintf(hdr, sizeof(hdr), "COV|START|%s|%lu|%s",
           (mime != nullptr && mime[0] != '\0') ? mime : "image/jpeg",
           static_cast<unsigned long>(length),
           coverPath_.c_str());
  sendLine(hdr);
}

void BleRemoteService::pumpCoverTransfer(uint32_t nowMs) {
  if (coverBuf_ == nullptr) return;
  if (state_ != BleConnState::Authorized || !stream_.isConnected()) {
    cancelCoverTransfer();
    return;
  }
  if ((nowMs - lastCoverChunkMs_) < 16UL) return;
  lastCoverChunkMs_ = nowMs;

  if (coverOffset_ >= coverLen_) {
    String done = String("COV|END|") + coverPath_;
    sendLine(done.c_str());
    cancelCoverTransfer();
    return;
  }

  static const char kB64[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  constexpr uint32_t kRawChunk = 120U;  // 120 bytes -> 160 Base64 chars -> fits in 1 BLE packet
  const uint32_t n = ((coverLen_ - coverOffset_) > kRawChunk)
                         ? kRawChunk
                         : (coverLen_ - coverOffset_);

  char pkt[176];
  memcpy(pkt, "COV|D|", 6);
  size_t outIdx = 6;
  const uint8_t* src = coverBuf_ + coverOffset_;
  for (uint32_t i = 0; i < n; i += 3) {
    const uint32_t b0 = src[i];
    const uint32_t b1 = (i + 1 < n) ? src[i + 1] : 0U;
    const uint32_t b2 = (i + 2 < n) ? src[i + 2] : 0U;
    const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
    pkt[outIdx++] = kB64[(triple >> 18) & 0x3FU];
    pkt[outIdx++] = kB64[(triple >> 12) & 0x3FU];
    pkt[outIdx++] = (i + 1 < n) ? kB64[(triple >> 6) & 0x3FU] : '=';
    pkt[outIdx++] = (i + 2 < n) ? kB64[triple & 0x3FU] : '=';
  }
  pkt[outIdx] = '\0';
  sendLine(pkt);
  coverOffset_ += n;

  if (coverOffset_ >= coverLen_) {
    String done = String("COV|END|") + coverPath_;
    sendLine(done.c_str());
    cancelCoverTransfer();
  }
}
