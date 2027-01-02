#include "ble_remote.h"

#include <stdio.h>
#include <stdlib.h>

BleRemoteService::BleRemoteService() : stream_(1024) {}

bool BleRemoteService::begin(const char* deviceName) {
  deviceName_ = (deviceName != nullptr && deviceName[0] != '\0') ? String(deviceName) : String("Espune");

  stream_.onConnect([this](const BLEConnInfo& /*info*/) {
    rawConnected_ = true;
    justConnectedFlag_ = true;
  });

  stream_.onDisconnect([this](const BLEConnInfo& /*info*/, uint8_t /*reason*/) {
    rawConnected_ = false;
    justConnectedFlag_ = false;
  });

  const BTStatus st = stream_.begin(deviceName_);
  started_ = static_cast<bool>(st);
  if (started_) {
    Serial.printf("[BLE] NimBLE NUS started as \"%s\"\n", deviceName_.c_str());
  } else {
    Serial.printf("[BLE] Start failed: %s\n", st.toString());
  }
  return started_;
}

bool BleRemoteService::consumeJustRequested() {
  if (justRequestedUiFlag_) {
    justRequestedUiFlag_ = false;
    return true;
  }
  return false;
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
  if (!started_ || !stream_.isConnected() || line == nullptr) return;
  const size_t len = strlen(line);
  if (len == 0) return;

  // Send in safe chunks <= 180 bytes so default & negotiated BLE MTUs never truncate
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
  state_ = BleConnState::Authorized;
  Serial.println("[BLE] Connection approved by user");
  sendLine("AUTH|OK");
  if (callbacks_.onRequestSync) {
    callbacks_.onRequestSync();
  }
}

void BleRemoteService::restartAdvertisingAfterReject() {
  stream_.end();
  delay(20);
  rawConnected_ = false;
  justConnectedFlag_ = false;
  state_ = BleConnState::Disconnected;
  rxLineBuf_ = "";
  const BTStatus st = stream_.begin(deviceName_);
  started_ = static_cast<bool>(st);
}

void BleRemoteService::rejectConnection() {
  if (state_ == BleConnState::Disconnected) return;
  Serial.println("[BLE] Connection rejected by user");
  sendLine("AUTH|DENY");
  delay(40);
  restartAdvertisingAfterReject();
}

void BleRemoteService::poll(uint32_t nowMs) {
  if (!started_) return;

  const bool connected = stream_.isConnected();

  // Transition: newly connected -> enter PendingApproval (wait for user confirmation on ESP32)
  if (justConnectedFlag_ && connected) {
    justConnectedFlag_ = false;
    state_ = BleConnState::PendingApproval;
    pendingSinceMs_ = nowMs;
    justRequestedUiFlag_ = true;
    rxLineBuf_ = "";
    Serial.println("[BLE] Peer connected -> waiting for on-screen user approval");
    sendLine("AUTH|WAIT");
  }

  // Transition: disconnected
  if (!connected && state_ != BleConnState::Disconnected) {
    Serial.println("[BLE] Peer disconnected");
    state_ = BleConnState::Disconnected;
    justRequestedUiFlag_ = false;
    rxLineBuf_ = "";
    return;
  }

  // Timeout pending approval after 20s
  if (state_ == BleConnState::PendingApproval &&
      (nowMs - pendingSinceMs_) >= kApprovalTimeoutMs) {
    Serial.println("[BLE] Approval timed out -> rejecting");
    rejectConnection();
    return;
  }

  // Drain incoming bytes
  while (stream_.available() > 0) {
    const int ch = stream_.read();
    if (ch < 0) break;
    if (ch == '\r') continue;
    if (ch == '\n') {
      if (rxLineBuf_.length() > 0) {
        if (state_ == BleConnState::Authorized) {
          handleCommandLine(rxLineBuf_);
        } else if (state_ == BleConnState::PendingApproval) {
          // Remind phone that user hasn't tapped Allow yet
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
