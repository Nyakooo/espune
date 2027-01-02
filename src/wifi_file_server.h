#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WiFi.h>
#include <esp_http_server.h>
#include <functional>
#include <stdint.h>

#include "sd_library.h"

enum class WifiTransferMode : uint8_t {
  Off = 0,
  ConnectingSta,
  StaReady,
  ApReady,
};

struct WifiSavedView {
  char ssid[36];
};

struct WifiTransferView {
  WifiTransferMode mode;
  char ssid[36];
  char ip[24];
  char mdnsHost[28];
  char activity[64];
  uint8_t uploadPct;
  bool busy;
  uint16_t rxKBps;  // Incoming into ESP32 (upload -> down arrow)
  uint16_t txKBps;  // Outgoing from ESP32 (download/read -> up arrow)
};

class WifiFileServer {
 public:
  static constexpr uint8_t kMaxSavedWifis = 6;

  explicit WifiFileServer(SdMusicLibrary& library);

  void loadSavedWifis();
  bool start();
  bool startSta(int savedIndex = -1);
  bool startAp();
  void stop();
  void poll();

  bool isActive() const { return active_; }
  bool isBusy() const { return busy_; }
  bool isHttpRunning() const { return httpd_ != nullptr; }
  WifiTransferView view() const;
  const char* lastFailReason() const { return lastFailReason_; }

  void setUiTickCallback(std::function<void()> cb) { uiTickCb_ = cb; }
  void setSdChangedCallback(std::function<void()> cb) { sdChangedCb_ = cb; }
  void setBeforeFileMutateCallback(std::function<void(const char*)> cb) { beforeFileMutateCb_ = cb; }
  void setTransferStateCallback(std::function<void(bool)> cb) { transferStateCb_ = cb; }
  void setLinkChangedCallback(std::function<void()> cb) { linkChangedCb_ = cb; }

  uint8_t savedWifiCount() const { return savedCount_; }
  uint8_t listSavedWifis(WifiSavedView* outList, uint8_t maxCount) const;
  void addOrUpdateWifi(const String& ssid, const String& pass);
  bool forgetWifiBySsid(const char* ssid);

 private:
  bool startHttpServer();
  void stopHttpServer();

  static void sendCorsHeaders(httpd_req_t* req);
  static esp_err_t sendJson(httpd_req_t* req, const char* status, const char* body);
  static String queryParam(httpd_req_t* req, const char* key);
  static String urlDecode(const char* src, size_t len);
  static String normalizePath(const String& raw);
  static String jsonEscape(const char* src);
  static String urlEncode(const char* src);

  static esp_err_t onOptions(httpd_req_t* req);
  static esp_err_t onRootPage(httpd_req_t* req);
  static esp_err_t onApiInfo(httpd_req_t* req);
  static esp_err_t onApiList(httpd_req_t* req);
  static esp_err_t onApiCover(httpd_req_t* req);
  static esp_err_t onApiDownload(httpd_req_t* req);
  static esp_err_t onApiUpload(httpd_req_t* req);
  static esp_err_t onApiMkdir(httpd_req_t* req);
  static esp_err_t onApiRename(httpd_req_t* req);
  static esp_err_t onApiCopy(httpd_req_t* req);
  static esp_err_t onApiDelete(httpd_req_t* req);
  static esp_err_t onApiWifiConfig(httpd_req_t* req);

  esp_err_t handleApiInfo(httpd_req_t* req);
  esp_err_t handleApiList(httpd_req_t* req);
  esp_err_t handleApiCover(httpd_req_t* req);
  esp_err_t handleApiDownload(httpd_req_t* req);
  esp_err_t handleApiUpload(httpd_req_t* req);
  esp_err_t handleApiMkdir(httpd_req_t* req);
  esp_err_t handleApiRename(httpd_req_t* req);
  esp_err_t handleApiCopy(httpd_req_t* req);
  esp_err_t handleApiDelete(httpd_req_t* req);
  esp_err_t handleApiWifiConfig(httpd_req_t* req);

  void saveWifisToNvs() const;
  void setActivity(const char* text, bool busy = false, uint8_t pct = 0);
  void recordRxBytes(size_t n);
  void recordTxBytes(size_t n);
  void updateRates(uint32_t nowMs);

  struct SavedWifiCred {
    char ssid[36];
    char pass[68];
  };

  SdMusicLibrary& library_;
  httpd_handle_t httpd_ = nullptr;
  DNSServer dnsServer_;
  mutable portMUX_TYPE stateMux_ = portMUX_INITIALIZER_UNLOCKED;

  volatile bool active_ = false;
  bool mdnsStarted_ = false;
  bool dnsStarted_ = false;
  WifiTransferMode mode_ = WifiTransferMode::Off;
  std::function<void()> uiTickCb_{};
  std::function<void()> sdChangedCb_{};
  std::function<void(const char*)> beforeFileMutateCb_{};
  std::function<void(bool)> transferStateCb_{};
  std::function<void()> linkChangedCb_{};
  uint32_t lastUiTickMs_ = 0;

  SavedWifiCred savedWifis_[kMaxSavedWifis]{};
  uint8_t savedCount_ = 0;

  char ssidBuf_[36]{};
  char ipBuf_[24]{};
  char activityBuf_[64] = "等待连接";
  char lastFailReason_[36]{};
  volatile uint8_t uploadPct_ = 0;
  volatile bool busy_ = false;

  uint32_t rateWindowStartMs_ = 0;
  uint32_t rxWindowBytes_ = 0;
  uint32_t txWindowBytes_ = 0;
  volatile uint16_t rxKBps_ = 0;
  volatile uint16_t txKBps_ = 0;
  uint32_t lastTrafficMs_ = 0;

  volatile bool pendingReconnect_ = false;
  volatile uint32_t reconnectAtMs_ = 0;
  uint32_t lastLinkCheckMs_ = 0;
  bool staLinkWasUp_ = false;
};
