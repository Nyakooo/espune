#pragma once

#include <FS.h>
#include <LittleFS.h>
#include <mp3dec.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_source.h"

struct Mp3TrackSpec {
  const char* filePath;
  const char* displayTitle;
};

class Mp3FileAudioSource : public AudioSource {
 public:
  Mp3FileAudioSource(const Mp3TrackSpec* tracks, uint8_t trackCount);
  ~Mp3FileAudioSource() override;

  bool begin();
  bool isReady() const { return ready_; }
  uint32_t sampleRate() const { return sampleRate_; }
  uint32_t bitrate() const { return bitrate_; }

  uint8_t trackCount() const override;
  const char* trackTitle(uint8_t index) const override;
  uint32_t durationMs(uint8_t index) const override;
  bool openTrack(uint8_t index) override;
  uint32_t positionMs() const override;
  size_t readFrames(int16_t* stereoOut, size_t maxFrames) override;

 private:
  static constexpr uint8_t kMaxTracks = 8;
  static constexpr size_t kInBufSize = MAINBUF_SIZE * 2;
  static constexpr size_t kMaxDecodedSamples = MAX_NCHAN * MAX_NGRAN * MAX_NSAMP;

  void closeFile();
  bool resetDecoder();
  bool probeTrackDuration(uint8_t index);
  bool refillInput();
  bool decodeNextFrame();

  const Mp3TrackSpec* tracks_;
  uint8_t requestedCount_ = 0;
  Mp3TrackSpec activeTracks_[kMaxTracks]{};
  uint32_t trackDurationsMs_[kMaxTracks]{};
  uint8_t activeCount_ = 0;
  uint8_t currentTrack_ = 0;

  File file_;
  HMP3Decoder decoder_ = nullptr;
  bool ready_ = false;
  bool eof_ = false;

  uint32_t fileSize_ = 0;
  uint32_t audioStartOffset_ = 0;
  uint32_t sampleRate_ = 44100;
  uint32_t bitrate_ = 320000;
  uint64_t playedFrames_ = 0;

  uint8_t inBuf_[kInBufSize]{};
  int inOffset_ = 0;
  int bytesLeft_ = 0;

  int16_t decodedPcm_[kMaxDecodedSamples]{};
  size_t decodedFrames_ = 0;
  size_t decodedReadPos_ = 0;
};
