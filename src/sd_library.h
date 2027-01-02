#pragma once

#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <functional>
#include <stdint.h>

#include "config.h"

enum class SdStatus : uint8_t {
  NotMounted = 0,
  MountFailed,
  EmptyDir,
  Ready,
};

enum class AudioCodecType : uint8_t {
  Mp3 = 0,
  Wav,
  Flac,
  Ogg,
  Aac,
  M4a,
  Aiff,
};

inline const char* audioCodecTag(AudioCodecType codec) {
  switch (codec) {
    case AudioCodecType::Mp3:  return "MP3";
    case AudioCodecType::Wav:  return "WAV";
    case AudioCodecType::Flac: return "FLAC";
    case AudioCodecType::Ogg:  return "OGG";
    case AudioCodecType::Aac:  return "AAC";
    case AudioCodecType::M4a:  return "M4A";
    case AudioCodecType::Aiff: return "AIFF";
    default:                   return "AUDIO";
  }
}

struct SdBrowserItem {
  char* fullPath;
  char* displayName;
  bool isDir;
  bool isParent;
  AudioCodecType codec;
};

struct SdTrackEntry {
  char* fullPath;
  char* displayTitle;
  uint32_t durationMs;
  AudioCodecType codec;
};

class SdMusicLibrary {
 public:
  SdMusicLibrary();
  ~SdMusicLibrary();

  bool mount();
  bool listDirectory(const char* dirPath);
  bool listDirectoryToCallback(
      const char* dirPath,
      const std::function<void(const char* fullPath, const char* displayName,
                               bool isDir, AudioCodecType codec)>& cb) const;
  uint16_t scanAllTracksToCallback(
      const std::function<bool(const char* fullPath, const char* displayTitle,
                               AudioCodecType codec)>& cb,
      uint16_t maxTracks = SD_MAX_TRACKS) const;
  bool loadPlaylistFromCurrentDir(const char* selectedTrackPath, uint16_t* outSelectedIndex);
  void clearBrowser();
  void clearPlaylist();

  void lock() const;
  void unlock() const;

  SdStatus status() const { return status_; }
  bool isMounted() const { return mounted_; }
  uint32_t activeFreqHz() const { return activeFreqHz_; }
  uint8_t lastDiagR1() const { return lastDiagR1_; }
  const char* cardTypeName() const;
  uint64_t cardSizeMB() const { return cardSizeMB_; }
  uint64_t usedSizeMB() const { return usedSizeMB_; }
  bool hasUsedSize() const { return hasUsedSize_; }
  void refreshUsedSizeAsync();
  bool deletePath(const char* path);
  bool renamePath(const char* fromPath, const char* toPath);
  bool copyPath(const char* fromPath, const char* toPath);
  bool usingPsram() const { return usingPsram_; }

  // Current browsed directory
  const char* currentDir() const { return currentDir_.c_str(); }
  uint16_t browserCount() const { return browserCount_; }
  const SdBrowserItem* browserItems() const { return browserItems_; }
  const SdBrowserItem* browserItemAt(uint16_t index) const;
  String parentDirOf(const char* dirPath) const;

  // Active playback playlist (tracks from the chosen folder)
  uint16_t trackCount() const { return trackCount_; }
  const SdTrackEntry* trackAt(uint16_t index) const;
  SdTrackEntry* mutableTrackAt(uint16_t index);
  File openFile(uint16_t index) const;

 private:
  bool appendBrowserItem(const char* fullPath, const char* displayName,
                         bool isDir, bool isParent, AudioCodecType codec);
  bool appendPlaylistTrack(const char* fullPath, const char* displayTitle,
                           AudioCodecType codec);

  static bool isIgnoredName(const char* name);
  static bool matchAudioCodec(const char* name, AudioCodecType* outCodec);
  static char* dupString(const char* src, bool* usedPsram);
  static void* allocMem(size_t bytes, bool* usedPsram);
  static const char* baseNameOf(const char* path);

  SPIClass sdSpi_;
  mutable SemaphoreHandle_t mutex_ = nullptr;
  bool spiStarted_ = false;
  bool mounted_ = false;
  SdStatus status_ = SdStatus::NotMounted;
  uint32_t activeFreqHz_ = 0;
  uint8_t lastDiagR1_ = 0xFF;
  uint8_t cardType_ = CARD_NONE;
  uint64_t cardSizeMB_ = 0;
  volatile uint64_t usedSizeMB_ = 0;
  volatile bool hasUsedSize_ = false;
  volatile bool usedScanRunning_ = false;
  bool usingPsram_ = false;

  String currentDir_ = "/";
  SdBrowserItem* browserItems_ = nullptr;
  uint16_t browserCount_ = 0;
  uint16_t browserCapacity_ = 0;

  SdTrackEntry* tracks_ = nullptr;
  uint16_t trackCount_ = 0;
  uint16_t trackCapacity_ = 0;
};
