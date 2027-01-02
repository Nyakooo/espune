#include "sd_library.h"

#include <Preferences.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <vector>

#include "config.h"

namespace {

int compareBrowserItems(const void* a, const void* b) {
  const auto* ia = static_cast<const SdBrowserItem*>(a);
  const auto* ib = static_cast<const SdBrowserItem*>(b);
  if (ia->isParent != ib->isParent) return ia->isParent ? -1 : 1;
  if (ia->isDir != ib->isDir) return ia->isDir ? -1 : 1;
  if (ia->displayName == nullptr && ib->displayName == nullptr) return 0;
  if (ia->displayName == nullptr) return -1;
  if (ib->displayName == nullptr) return 1;
  return strcasecmp(ia->displayName, ib->displayName);
}

void stripExtension(const char* fileName, char* out, size_t outSize) {
  if (fileName == nullptr || out == nullptr || outSize == 0) return;
  const char* dot = strrchr(fileName, '.');
  const size_t len = (dot != nullptr && dot > fileName)
                         ? static_cast<size_t>(dot - fileName)
                         : strlen(fileName);
  snprintf(out, outSize, "%.*s", static_cast<int>(len), fileName);
}

}  // namespace

SdMusicLibrary::SdMusicLibrary() : sdSpi_(HSPI) {
  mutex_ = xSemaphoreCreateRecursiveMutex();
}

SdMusicLibrary::~SdMusicLibrary() {
  clearBrowser();
  clearPlaylist();
  if (mutex_ != nullptr) {
    vSemaphoreDelete(mutex_);
    mutex_ = nullptr;
  }
}

void SdMusicLibrary::lock() const {
  if (mutex_ != nullptr) {
    xSemaphoreTakeRecursive(mutex_, portMAX_DELAY);
  }
}

void SdMusicLibrary::unlock() const {
  if (mutex_ != nullptr) {
    xSemaphoreGiveRecursive(mutex_);
  }
}

void* SdMusicLibrary::allocMem(size_t bytes, bool* usedPsram) {
  if (psramFound()) {
    void* p = ps_malloc(bytes);
    if (p != nullptr) {
      if (usedPsram != nullptr) *usedPsram = true;
      return p;
    }
  }
  return malloc(bytes);
}

char* SdMusicLibrary::dupString(const char* src, bool* usedPsram) {
  if (src == nullptr) return nullptr;
  const size_t len = strlen(src) + 1U;
  char* dst = static_cast<char*>(allocMem(len, usedPsram));
  if (dst != nullptr) {
    memcpy(dst, src, len);
  }
  return dst;
}

const char* SdMusicLibrary::baseNameOf(const char* path) {
  if (path == nullptr) return "";
  const char* slash = strrchr(path, '/');
  return (slash != nullptr) ? (slash + 1) : path;
}

bool SdMusicLibrary::isIgnoredName(const char* name) {
  if (name == nullptr || name[0] == '\0' || name[0] == '.') {
    return true;
  }
  static const char* const kIgnored[] = {
      "System Volume Information",
      "FOUND.000",
      "RECYCLER",
      "$RECYCLE.BIN",
      "__MACOSX",
  };
  for (const char* ig : kIgnored) {
    if (strcasecmp(name, ig) == 0) return true;
  }
  return false;
}

bool SdMusicLibrary::matchAudioCodec(const char* name, AudioCodecType* outCodec) {
  if (name == nullptr) return false;
  const char* dot = strrchr(name, '.');
  if (dot == nullptr || dot == name) return false;
  if (strcasecmp(dot, ".mp3") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Mp3;
    return true;
  }
  if (strcasecmp(dot, ".wav") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Wav;
    return true;
  }
  if (strcasecmp(dot, ".flac") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Flac;
    return true;
  }
  if (strcasecmp(dot, ".ogg") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Ogg;
    return true;
  }
  if (strcasecmp(dot, ".aac") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Aac;
    return true;
  }
  if (strcasecmp(dot, ".m4a") == 0 || strcasecmp(dot, ".mp4") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::M4a;
    return true;
  }
  if (strcasecmp(dot, ".aif") == 0 || strcasecmp(dot, ".aiff") == 0) {
    if (outCodec != nullptr) *outCodec = AudioCodecType::Aiff;
    return true;
  }
  return false;
}

void SdMusicLibrary::clearBrowser() {
  if (browserItems_ != nullptr) {
    for (uint16_t i = 0; i < browserCount_; ++i) {
      free(browserItems_[i].fullPath);
      free(browserItems_[i].displayName);
    }
    free(browserItems_);
    browserItems_ = nullptr;
  }
  browserCount_ = 0;
  browserCapacity_ = 0;
}

void SdMusicLibrary::clearPlaylist() {
  if (tracks_ != nullptr) {
    for (uint16_t i = 0; i < trackCount_; ++i) {
      free(tracks_[i].fullPath);
      free(tracks_[i].displayTitle);
    }
    free(tracks_);
    tracks_ = nullptr;
  }
  trackCount_ = 0;
  trackCapacity_ = 0;
}

bool SdMusicLibrary::mount() {
  clearBrowser();
  if (mounted_) {
    SD.end();
    mounted_ = false;
  }

  if (spiStarted_) {
    sdSpi_.end();
    spiStarted_ = false;
  }

  // Probe raw MISO idle level before attaching HSPI
  pinMode(SD_MISO_PIN, INPUT);
  const int misoFloat = digitalRead(SD_MISO_PIN);
  pinMode(SD_MISO_PIN, INPUT_PULLUP);
  const int misoPullup = digitalRead(SD_MISO_PIN);

  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);
  delay(50);

  Serial.printf("[SD:INIT] Pins: SCK=%d, MISO=%d, MOSI=%d, CS=%d (MISO float=%d, pullup=%d)\n",
                SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN, misoFloat, misoPullup);

  sdSpi_.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
  spiStarted_ = true;

  // High-speed HSPI ladder: 20 MHz -> 10 MHz -> 4 MHz -> 1 MHz
  static constexpr uint32_t kTryFreqs[] = {
      20000000UL,
      SD_SPI_FREQ_HZ,           // 10 MHz
      SD_SPI_FALLBACK_FREQ_HZ,  // 4 MHz
      1000000UL,
  };
  bool beginOk = false;
  for (uint32_t freq : kTryFreqs) {
    Serial.printf("[SD:TRY] SD.begin(CS=%d, HSPI, freq=%lu Hz) ... ",
                  SD_CS_PIN, static_cast<unsigned long>(freq));
    if (SD.begin(SD_CS_PIN, sdSpi_, freq)) {
      Serial.println("OK");
      activeFreqHz_ = freq;
      beginOk = true;
      break;
    }
    Serial.println("FAIL");
    SD.end();
    delay(30);
  }

  if (!beginOk) {
    // Raw SPI CMD0 probe at 400kHz to diagnose wiring vs filesystem
    sdSpi_.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
    digitalWrite(SD_CS_PIN, HIGH);
    for (int i = 0; i < 10; ++i) sdSpi_.transfer(0xFF);
    digitalWrite(SD_CS_PIN, LOW);
    sdSpi_.transfer(0x40);
    sdSpi_.transfer(0x00);
    sdSpi_.transfer(0x00);
    sdSpi_.transfer(0x00);
    sdSpi_.transfer(0x00);
    sdSpi_.transfer(0x95);
    uint8_t r1 = 0xFF;
    for (int i = 0; i < 16; ++i) {
      r1 = sdSpi_.transfer(0xFF);
      if ((r1 & 0x80) == 0) break;
    }
    digitalWrite(SD_CS_PIN, HIGH);
    sdSpi_.transfer(0xFF);
    sdSpi_.endTransaction();
    lastDiagR1_ = r1;

    cardType_ = SD.cardType();
    cardSizeMB_ = 0;
    activeFreqHz_ = 0;
    status_ = SdStatus::MountFailed;
    Serial.printf("[SD:DIAG] Result=FAIL | cardType=%s | cardSize=0 MB | Raw CMD0 R1=0x%02X\n",
                  cardTypeName(), static_cast<unsigned>(lastDiagR1_));

    // Pure GPIO bit-bang CMD0 (~100kHz) + 24-permutation pin scan
    {
      sdSpi_.end();
      spiStarted_ = false;
      pinMode(SD_CS_PIN, OUTPUT);
      pinMode(SD_SCK_PIN, OUTPUT);
      pinMode(SD_MOSI_PIN, OUTPUT);
      pinMode(SD_MISO_PIN, INPUT_PULLUP);

      auto bbTransfer = [](uint8_t out) -> uint8_t {
        uint8_t in = 0;
        for (int b = 7; b >= 0; --b) {
          digitalWrite(SD_MOSI_PIN, (out >> b) & 1);
          delayMicroseconds(5);
          digitalWrite(SD_SCK_PIN, HIGH);
          delayMicroseconds(5);
          in = static_cast<uint8_t>((in << 1) | (digitalRead(SD_MISO_PIN) ? 1 : 0));
          digitalWrite(SD_SCK_PIN, LOW);
        }
        return in;
      };

      digitalWrite(SD_SCK_PIN, LOW);
      digitalWrite(SD_MOSI_PIN, HIGH);
      digitalWrite(SD_CS_PIN, HIGH);
      for (int i = 0; i < 12; ++i) bbTransfer(0xFF);
      digitalWrite(SD_CS_PIN, LOW);
      delayMicroseconds(20);
      bbTransfer(0x40);
      bbTransfer(0x00);
      bbTransfer(0x00);
      bbTransfer(0x00);
      bbTransfer(0x00);
      bbTransfer(0x95);
      uint8_t r1BB = 0xFF;
      for (int i = 0; i < 20; ++i) {
        r1BB = bbTransfer(0xFF);
        if ((r1BB & 0x80) == 0) break;
      }
      digitalWrite(SD_CS_PIN, HIGH);
      bbTransfer(0xFF);
      Serial.printf("[SD:DIAG] Pure GPIO Bit-Bang CMD0 (~100kHz) R1=0x%02X\n",
                    static_cast<unsigned>(r1BB));

      // Scan all 24 permutations of {16, 17, 18, 8} to catch any reversed/shifted 4-pin wiring
      if (r1BB != 0x01) {
        const int pins[4] = {SD_CS_PIN, SD_SCK_PIN, SD_MOSI_PIN, SD_MISO_PIN};
        bool foundAny = false;
        for (int ic = 0; ic < 4; ++ic) {
          for (int ik = 0; ik < 4; ++ik) {
            if (ik == ic) continue;
            for (int io = 0; io < 4; ++io) {
              if (io == ic || io == ik) continue;
              const int ii = 6 - ic - ik - io;
              const int pCs = pins[ic], pSck = pins[ik], pMosi = pins[io], pMiso = pins[ii];
              pinMode(pCs, OUTPUT);
              pinMode(pSck, OUTPUT);
              pinMode(pMosi, OUTPUT);
              pinMode(pMiso, INPUT_PULLUP);
              auto xfer = [&](uint8_t out) -> uint8_t {
                uint8_t in = 0;
                for (int b = 7; b >= 0; --b) {
                  digitalWrite(pMosi, (out >> b) & 1);
                  delayMicroseconds(4);
                  digitalWrite(pSck, HIGH);
                  delayMicroseconds(4);
                  in = static_cast<uint8_t>((in << 1) | (digitalRead(pMiso) ? 1 : 0));
                  digitalWrite(pSck, LOW);
                }
                return in;
              };
              digitalWrite(pSck, LOW);
              digitalWrite(pMosi, HIGH);
              digitalWrite(pCs, HIGH);
              for (int k = 0; k < 10; ++k) xfer(0xFF);
              digitalWrite(pCs, LOW);
              delayMicroseconds(10);
              xfer(0x40); xfer(0x00); xfer(0x00); xfer(0x00); xfer(0x00); xfer(0x95);
              uint8_t r = 0xFF;
              for (int k = 0; k < 16; ++k) {
                r = xfer(0xFF);
                if ((r & 0x80) == 0) break;
              }
              digitalWrite(pCs, HIGH);
              xfer(0xFF);
              if (r == 0x01) {
                Serial.printf("[SD:FOUND!] Valid CMD0=0x01 at CS=%d, SCK=%d, MOSI=%d, MISO=%d\n",
                              pCs, pSck, pMosi, pMiso);
                foundAny = true;
              }
            }
          }
        }
        if (!foundAny) {
          Serial.println("[SD:DIAG] None of the 24 permutations of {16,17,18,8} returned CMD0=0x01");
        }
      }
    }
    return false;
  }

  cardType_ = SD.cardType();
  const uint64_t sizeBytes = SD.cardSize();
  cardSizeMB_ = sizeBytes / (1024ULL * 1024ULL);
  Serial.printf("[SD:DIAG] Result=OK | freq=%lu Hz | cardType=%s | cardSize=%llu bytes (%llu MB)\n",
                static_cast<unsigned long>(activeFreqHz_),
                cardTypeName(),
                static_cast<unsigned long long>(sizeBytes),
                static_cast<unsigned long long>(cardSizeMB_));

  if (cardType_ == CARD_NONE) {
    SD.end();
    activeFreqHz_ = 0;
    cardSizeMB_ = 0;
    status_ = SdStatus::MountFailed;
    return false;
  }

  lastDiagR1_ = 0x01;
  mounted_ = true;
  status_ = SdStatus::Ready;
  {
    Preferences p;
    if (p.begin("espune_sd", true)) {
      if (p.isKey("used_mb")) {
        usedSizeMB_ = p.getULong64("used_mb", 0ULL);
        hasUsedSize_ = true;
      }
      p.end();
    }
  }
  return true;
}

bool SdMusicLibrary::appendBrowserItem(const char* fullPath, const char* displayName,
                                       bool isDir, bool isParent, AudioCodecType codec) {
  if (browserCount_ >= SD_MAX_TRACKS) return false;
  if (browserCount_ >= browserCapacity_) {
    uint16_t nextCap = (browserCapacity_ == 0) ? 32U : static_cast<uint16_t>(browserCapacity_ * 2U);
    if (nextCap > SD_MAX_TRACKS) nextCap = SD_MAX_TRACKS;
    SdBrowserItem* nextBuf =
        static_cast<SdBrowserItem*>(allocMem(sizeof(SdBrowserItem) * nextCap, &usingPsram_));
    if (nextBuf == nullptr) return false;
    if (browserItems_ != nullptr && browserCount_ > 0) {
      memcpy(nextBuf, browserItems_, sizeof(SdBrowserItem) * browserCount_);
      free(browserItems_);
    }
    browserItems_ = nextBuf;
    browserCapacity_ = nextCap;
  }

  char* pathCopy = dupString(fullPath, &usingPsram_);
  char* nameCopy = dupString(displayName, &usingPsram_);
  if (pathCopy == nullptr || nameCopy == nullptr) {
    free(pathCopy);
    free(nameCopy);
    return false;
  }

  browserItems_[browserCount_].fullPath = pathCopy;
  browserItems_[browserCount_].displayName = nameCopy;
  browserItems_[browserCount_].isDir = isDir;
  browserItems_[browserCount_].isParent = isParent;
  browserItems_[browserCount_].codec = codec;
  ++browserCount_;
  return true;
}

bool SdMusicLibrary::appendPlaylistTrack(const char* fullPath, const char* displayTitle,
                                         AudioCodecType codec) {
  if (trackCount_ >= SD_MAX_TRACKS) return false;
  if (trackCount_ >= trackCapacity_) {
    uint16_t nextCap = (trackCapacity_ == 0) ? 32U : static_cast<uint16_t>(trackCapacity_ * 2U);
    if (nextCap > SD_MAX_TRACKS) nextCap = SD_MAX_TRACKS;
    SdTrackEntry* nextBuf =
        static_cast<SdTrackEntry*>(allocMem(sizeof(SdTrackEntry) * nextCap, &usingPsram_));
    if (nextBuf == nullptr) return false;
    if (tracks_ != nullptr && trackCount_ > 0) {
      memcpy(nextBuf, tracks_, sizeof(SdTrackEntry) * trackCount_);
      free(tracks_);
    }
    tracks_ = nextBuf;
    trackCapacity_ = nextCap;
  }

  char* pathCopy = dupString(fullPath, &usingPsram_);
  char* titleCopy = dupString(displayTitle, &usingPsram_);
  if (pathCopy == nullptr || titleCopy == nullptr) {
    free(pathCopy);
    free(titleCopy);
    return false;
  }

  tracks_[trackCount_].fullPath = pathCopy;
  tracks_[trackCount_].displayTitle = titleCopy;
  tracks_[trackCount_].durationMs = 0;
  tracks_[trackCount_].codec = codec;
  ++trackCount_;
  return true;
}

String SdMusicLibrary::parentDirOf(const char* dirPath) const {
  if (dirPath == nullptr || strcmp(dirPath, "/") == 0) {
    return "/";
  }
  String p(dirPath);
  while (p.length() > 1 && p.endsWith("/")) {
    p.remove(p.length() - 1);
  }
  const int slash = p.lastIndexOf('/');
  if (slash <= 0) {
    return "/";
  }
  return p.substring(0, slash);
}

bool SdMusicLibrary::listDirectory(const char* dirPath) {
  if (!mounted_) {
    status_ = SdStatus::MountFailed;
    return false;
  }

  // Copy dirPath BEFORE clearBrowser() because dirPath often points into browserItems_!
  String target = (dirPath != nullptr && dirPath[0] != '\0') ? String(dirPath) : String("/");

  lock();
  File dir = SD.open(target.c_str());
  const bool validDir = (dir && dir.isDirectory());
  if (!validDir) {
    if (dir) dir.close();
    unlock();
    return false;
  }
  unlock();

  clearBrowser();
  currentDir_ = target;

  if (target != "/") {
    String parent = parentDirOf(target.c_str());
    appendBrowserItem(parent.c_str(), "..", true, true, AudioCodecType::Mp3);
  }

  // Acquire the SD lock per directory entry (not across the entire scan) so Core 1's
  // high-bitrate FLAC reader can slip in and refill its 32KB buffer without stuttering.
  uint16_t scanned = 0;
  while (true) {
    lock();
    File entry = dir.openNextFile();
    if (!entry) {
      unlock();
      break;
    }
    const bool isDir = entry.isDirectory();
    String leafCopy(baseNameOf(entry.name()));
    entry.close();
    unlock();

    if (!isIgnoredName(leafCopy.c_str())) {
      String fullPath = (target == "/") ? (String("/") + leafCopy)
                                        : (target + "/" + leafCopy);

      if (isDir) {
        appendBrowserItem(fullPath.c_str(), leafCopy.c_str(), true, false, AudioCodecType::Mp3);
      } else {
        AudioCodecType codec = AudioCodecType::Mp3;
        if (matchAudioCodec(leafCopy.c_str(), &codec)) {
          char titleBuf[160]{};
          stripExtension(leafCopy.c_str(), titleBuf, sizeof(titleBuf));
          appendBrowserItem(fullPath.c_str(), titleBuf, false, false, codec);
        }
      }
    }

    if (browserCount_ >= SD_MAX_TRACKS) break;
    if ((++scanned & 0x03U) == 0U) {
      vTaskDelay(1);
    }
  }

  lock();
  dir.close();
  unlock();

  if (browserCount_ > 1) {
    qsort(browserItems_, browserCount_, sizeof(SdBrowserItem), compareBrowserItems);
  }

  status_ = (browserCount_ == 0) ? SdStatus::EmptyDir : SdStatus::Ready;
  return true;
}

bool SdMusicLibrary::listDirectoryToCallback(
    const char* dirPath,
    const std::function<void(const char* fullPath, const char* displayName,
                             bool isDir, AudioCodecType codec)>& cb) const {
  if (!mounted_ || !cb) return false;

  String target = (dirPath != nullptr && dirPath[0] != '\0') ? String(dirPath) : String("/");
  lock();
  File dir = SD.open(target.c_str());
  const bool validDir = (dir && dir.isDirectory());
  if (!validDir) {
    if (dir) dir.close();
    unlock();
    return false;
  }
  unlock();

  uint16_t scanned = 0;
  while (true) {
    lock();
    File entry = dir.openNextFile();
    if (!entry) {
      unlock();
      break;
    }
    const bool isDir = entry.isDirectory();
    String leafCopy(baseNameOf(entry.name()));
    entry.close();
    unlock();

    if (!isIgnoredName(leafCopy.c_str())) {
      String fullPath = (target == "/") ? (String("/") + leafCopy)
                                        : (target + "/" + leafCopy);
      if (isDir) {
        cb(fullPath.c_str(), leafCopy.c_str(), true, AudioCodecType::Mp3);
      } else {
        AudioCodecType codec = AudioCodecType::Mp3;
        if (matchAudioCodec(leafCopy.c_str(), &codec)) {
          char titleBuf[160]{};
          stripExtension(leafCopy.c_str(), titleBuf, sizeof(titleBuf));
          cb(fullPath.c_str(), titleBuf, false, codec);
        }
      }
    }

    if (++scanned >= SD_MAX_TRACKS) break;
    if ((scanned & 0x03U) == 0U) {
      vTaskDelay(1);
    }
  }

  lock();
  dir.close();
  unlock();
  return true;
}

uint16_t SdMusicLibrary::scanAllTracksToCallback(
    const std::function<bool(const char* fullPath, const char* displayTitle,
                             AudioCodecType codec)>& cb,
    uint16_t maxTracks) const {
  if (!mounted_ || !cb) return 0;

  struct DirTask {
    String path;
    uint8_t depth;
  };
  std::vector<DirTask> stack;
  stack.push_back(DirTask{String("/"), 0});

  uint16_t totalFound = 0;
  uint16_t entriesVisited = 0;
  bool keepGoing = true;

  while (!stack.empty() && keepGoing && totalFound < maxTracks) {
    DirTask cur = stack.back();
    stack.pop_back();

    lock();
    File dir = SD.open(cur.path.c_str());
    const bool validDir = (dir && dir.isDirectory());
    if (!validDir) {
      if (dir) dir.close();
      unlock();
      continue;
    }
    unlock();

    while (keepGoing && totalFound < maxTracks) {
      lock();
      File entry = dir.openNextFile();
      if (!entry) {
        unlock();
        break;
      }
      const bool isDir = entry.isDirectory();
      String leafCopy(baseNameOf(entry.name()));
      entry.close();
      unlock();

      if (!isIgnoredName(leafCopy.c_str())) {
        String fullPath = (cur.path == "/") ? (String("/") + leafCopy)
                                            : (cur.path + "/" + leafCopy);
        if (isDir) {
          if (cur.depth < SD_MAX_SCAN_DEPTH) {
            stack.push_back(DirTask{fullPath, static_cast<uint8_t>(cur.depth + 1U)});
          }
        } else {
          AudioCodecType codec = AudioCodecType::Mp3;
          if (matchAudioCodec(leafCopy.c_str(), &codec)) {
            char titleBuf[160]{};
            stripExtension(leafCopy.c_str(), titleBuf, sizeof(titleBuf));
            ++totalFound;
            if (!cb(fullPath.c_str(), titleBuf, codec)) {
              keepGoing = false;
            }
          }
        }
      }

      if ((++entriesVisited & 0x03U) == 0U) {
        vTaskDelay(1);
      }
    }

    lock();
    dir.close();
    unlock();
  }

  return totalFound;
}

bool SdMusicLibrary::loadPlaylistFromCurrentDir(const char* selectedTrackPath,
                                                uint16_t* outSelectedIndex) {
  lock();
  String selected = (selectedTrackPath != nullptr) ? String(selectedTrackPath) : String("");
  clearPlaylist();
  uint16_t foundIdx = 0;
  bool matched = false;

  for (uint16_t i = 0; i < browserCount_; ++i) {
    if (browserItems_[i].isDir) continue;
    if (appendPlaylistTrack(browserItems_[i].fullPath, browserItems_[i].displayName,
                            browserItems_[i].codec)) {
      if (selected.length() > 0 && selected == browserItems_[i].fullPath) {
        foundIdx = static_cast<uint16_t>(trackCount_ - 1U);
        matched = true;
      }
    }
  }

  if (outSelectedIndex != nullptr) {
    *outSelectedIndex = matched ? foundIdx : 0U;
  }
  const bool ok = (trackCount_ > 0);
  unlock();
  return ok;
}

const char* SdMusicLibrary::cardTypeName() const {
  switch (cardType_) {
    case CARD_MMC:  return "MMC";
    case CARD_SD:   return "SDSC";
    case CARD_SDHC: return "SDHC/SDXC";
    default:        return "NONE";
  }
}

const SdBrowserItem* SdMusicLibrary::browserItemAt(uint16_t index) const {
  if (index >= browserCount_ || browserItems_ == nullptr) return nullptr;
  return &browserItems_[index];
}

const SdTrackEntry* SdMusicLibrary::trackAt(uint16_t index) const {
  if (index >= trackCount_ || tracks_ == nullptr) return nullptr;
  return &tracks_[index];
}

SdTrackEntry* SdMusicLibrary::mutableTrackAt(uint16_t index) {
  if (index >= trackCount_ || tracks_ == nullptr) return nullptr;
  return &tracks_[index];
}

File SdMusicLibrary::openFile(uint16_t index) const {
  if (!mounted_ || index >= trackCount_ || tracks_ == nullptr) {
    return File();
  }
  return SD.open(tracks_[index].fullPath, FILE_READ);
}

void SdMusicLibrary::refreshUsedSizeAsync() {
  if (!mounted_ || usedScanRunning_) return;
  usedScanRunning_ = true;
  xTaskCreatePinnedToCore(
      [](void* arg) {
        auto* self = static_cast<SdMusicLibrary*>(arg);
        const uint32_t t0 = millis();
        self->lock();
        const uint64_t usedBytes = SD.usedBytes();
        self->unlock();
        const uint64_t mb = usedBytes / (1024ULL * 1024ULL);
        self->usedSizeMB_ = mb;
        self->hasUsedSize_ = true;
        {
          Preferences p;
          if (p.begin("espune_sd", false)) {
            p.putULong64("used_mb", mb);
            p.end();
          }
        }
        Serial.printf("[SD] Exact used space: %llu MB (%.2f GB) in %lu ms\n",
                      static_cast<unsigned long long>(mb),
                      static_cast<double>(mb) / 1024.0,
                      static_cast<unsigned long>(millis() - t0));
        self->usedScanRunning_ = false;
        vTaskDelete(nullptr);
      },
      "sd_used", 4096, this, 1, nullptr, 0);
}

namespace {

bool deleteSdRecursiveLocked(const String& path) {
  if (path.isEmpty() || path == "/") return false;
  File f = SD.open(path.c_str());
  if (!f) return false;
  if (!f.isDirectory()) {
    f.close();
    return SD.remove(path.c_str());
  }
  std::vector<String> children;
  while (true) {
    File entry = f.openNextFile();
    if (!entry) break;
    const char* rawName = entry.name();
    const char* slash = strrchr(rawName, '/');
    const char* leaf = (slash != nullptr) ? (slash + 1) : rawName;
    if (leaf[0] != '\0') {
      children.push_back(path + "/" + leaf);
    }
    entry.close();
  }
  f.close();
  for (const auto& ch : children) {
    deleteSdRecursiveLocked(ch);
  }
  return SD.rmdir(path.c_str());
}

}  // namespace

bool SdMusicLibrary::deletePath(const char* path) {
  if (!mounted_ || path == nullptr || path[0] != '/' || strcmp(path, "/") == 0) {
    return false;
  }
  String clean(path);
  clean.replace("..", "");
  while (clean.length() > 1 && clean.endsWith("/")) {
    clean.remove(clean.length() - 1);
  }
  if (clean.length() <= 1) return false;

  lock();
  const bool ok = deleteSdRecursiveLocked(clean);
  unlock();
  if (ok) {
    refreshUsedSizeAsync();
  }
  return ok;
}

bool SdMusicLibrary::renamePath(const char* fromPath, const char* toPath) {
  if (!mounted_ || fromPath == nullptr || toPath == nullptr ||
      fromPath[0] != '/' || toPath[0] != '/' ||
      strcmp(fromPath, "/") == 0 || strcmp(toPath, "/") == 0) {
    return false;
  }
  String src(fromPath);
  String dst(toPath);
  src.replace("..", "");
  dst.replace("..", "");
  while (src.length() > 1 && src.endsWith("/")) src.remove(src.length() - 1);
  while (dst.length() > 1 && dst.endsWith("/")) dst.remove(dst.length() - 1);
  if (src.length() <= 1 || dst.length() <= 1 || src == dst) return false;

  lock();
  const bool ok = SD.rename(src.c_str(), dst.c_str());
  unlock();
  return ok;
}

namespace {

bool copyFileChunked(const SdMusicLibrary& lib, const String& src, const String& dst) {
  lib.lock();
  File in = SD.open(src.c_str(), FILE_READ);
  if (!in || in.isDirectory()) {
    if (in) in.close();
    lib.unlock();
    return false;
  }
  if (SD.exists(dst.c_str())) {
    SD.remove(dst.c_str());
  }
  File out = SD.open(dst.c_str(), FILE_WRITE);
  if (!out) {
    in.close();
    lib.unlock();
    return false;
  }
  lib.unlock();

  uint8_t* buf = static_cast<uint8_t*>(psramFound() ? ps_malloc(4096) : malloc(4096));
  if (buf == nullptr) {
    lib.lock();
    in.close();
    out.close();
    lib.unlock();
    return false;
  }

  bool ok = true;
  while (true) {
    lib.lock();
    const size_t n = in.read(buf, 4096);
    if (n > 0) {
      if (out.write(buf, n) != n) ok = false;
    }
    lib.unlock();
    if (!ok || n == 0) break;
    vTaskDelay(1);
  }

  free(buf);
  lib.lock();
  in.close();
  out.flush();
  out.close();
  lib.unlock();
  return ok;
}

bool copyRecursive(const SdMusicLibrary& lib, const String& src, const String& dst, uint8_t depth) {
  if (depth > 8 || src == dst) return false;
  if (dst.startsWith(src + "/")) return false;  // Prevent copying a folder into itself

  lib.lock();
  File f = SD.open(src.c_str());
  if (!f) {
    lib.unlock();
    return false;
  }
  const bool isDir = f.isDirectory();
  if (!isDir) {
    f.close();
    lib.unlock();
    return copyFileChunked(lib, src, dst);
  }

  SD.mkdir(dst.c_str());
  std::vector<String> names;
  while (true) {
    File entry = f.openNextFile();
    if (!entry) break;
    const char* rawName = entry.name();
    const char* slash = strrchr(rawName, '/');
    const char* leaf = (slash != nullptr) ? (slash + 1) : rawName;
    if (leaf[0] != '\0') names.push_back(String(leaf));
    entry.close();
  }
  f.close();
  lib.unlock();

  bool allOk = true;
  for (const auto& name : names) {
    if (!copyRecursive(lib, src + "/" + name, dst + "/" + name, depth + 1)) {
      allOk = false;
    }
  }
  return allOk;
}

}  // namespace

bool SdMusicLibrary::copyPath(const char* fromPath, const char* toPath) {
  if (!mounted_ || fromPath == nullptr || toPath == nullptr ||
      fromPath[0] != '/' || toPath[0] != '/' ||
      strcmp(fromPath, "/") == 0 || strcmp(toPath, "/") == 0) {
    return false;
  }
  String src(fromPath);
  String dst(toPath);
  src.replace("..", "");
  dst.replace("..", "");
  while (src.length() > 1 && src.endsWith("/")) src.remove(src.length() - 1);
  while (dst.length() > 1 && dst.endsWith("/")) dst.remove(dst.length() - 1);
  if (src.length() <= 1 || dst.length() <= 1 || src == dst) return false;

  const bool ok = copyRecursive(*this, src, dst, 0);
  if (ok) {
    refreshUsedSizeAsync();
  }
  return ok;
}
