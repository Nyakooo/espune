#pragma once

#include <FS.h>
#include <aacdec.h>
#include <mp3dec.h>
#include <stddef.h>
#include <stdint.h>

#include "audio_source.h"
#include "sd_library.h"

class Mp3FileAudioSource : public AudioSource {
 public:
  explicit Mp3FileAudioSource(SdMusicLibrary& library);
  ~Mp3FileAudioSource() override;

  bool begin(uint16_t startIndex = 0);
  void stop();
  bool isReady() const { return ready_; }
  uint32_t sampleRate() const override { return sampleRate_; }
  uint32_t bitrate() const { return bitrate_; }

  uint16_t trackCount() const override;
  const char* trackTitle(uint16_t index) const override;
  uint32_t durationMs(uint16_t index) const override;
  bool openTrack(uint16_t index) override;
  bool seekToMs(uint32_t targetMs) override;
  uint32_t positionMs() const override;
  size_t readFrames(int16_t* stereoOut, size_t maxFrames) override;

 private:
  struct M4aSample {
    uint32_t offset;
    uint32_t size;
  };

  static constexpr size_t kInBufSize = 32768;
  static constexpr size_t kMaxDecodedSamples = 4096;

  void closeAllDecoders();
  bool ensureBuffers();
  bool resetMp3Decoder();
  bool resetAacDecoder();
  bool openMp3Track(uint16_t index);
  bool openWavTrack(uint16_t index);
  bool openAiffTrack(uint16_t index);
  bool openFlacTrack(uint16_t index);
  bool openOggTrack(uint16_t index);
  bool openAacTrack(uint16_t index);
  bool openM4aTrack(uint16_t index);
  bool refillInput();
  bool decodeNextMp3Frame();
  bool decodeNextAacFrame();
  bool decodeNextM4aFrame();
  size_t readWavFrames(int16_t* stereoOut, size_t maxFrames);
  size_t readAiffFrames(int16_t* stereoOut, size_t maxFrames);
  size_t readFlacFrames(int16_t* stereoOut, size_t maxFrames);
  size_t readOggFrames(int16_t* stereoOut, size_t maxFrames);

  static size_t flacOnRead(void* pUserData, void* pBufferOut, size_t bytesToRead);
  static uint32_t flacOnSeek(void* pUserData, int offset, int origin);
  static uint32_t flacOnTell(void* pUserData, int64_t* pCursor);

  SdMusicLibrary& library_;
  uint16_t currentTrack_ = 0;
  AudioCodecType activeCodec_ = AudioCodecType::Mp3;

  File file_;
  HMP3Decoder decoder_ = nullptr;
  HAACDecoder aacDecoder_ = nullptr;
  void* flac_ = nullptr;
  void* vorbis_ = nullptr;
  uint8_t* vorbisAllocBuf_ = nullptr;
  M4aSample* m4aSamples_ = nullptr;
  uint32_t m4aSampleCount_ = 0;
  uint32_t m4aSampleIndex_ = 0;
  uint16_t aacChannels_ = 2;
  uint32_t aacSamplesPerFrame_ = 1024;
  bool ready_ = false;
  bool eof_ = false;

  uint32_t fileSize_ = 0;
  uint32_t audioStartOffset_ = 0;
  uint32_t wavDataTotal_ = 0;
  uint32_t wavDataRemaining_ = 0;
  uint16_t wavChannels_ = 2;
  uint16_t wavBitsPerSample_ = 16;
  uint16_t flacChannels_ = 2;
  uint32_t sampleRate_ = 44100;
  uint32_t bitrate_ = 320000;
  uint64_t playedFrames_ = 0;

  // 16KB sliding read-ahead cache for FLAC (reuses inBuf_)
  uint32_t flacFilePos_ = 0;
  uint32_t flacBufStart_ = 0;
  uint32_t flacBufLen_ = 0;

  uint8_t* inBuf_ = nullptr;
  int inOffset_ = 0;
  int bytesLeft_ = 0;

  int16_t* decodedPcm_ = nullptr;
  size_t decodedFrames_ = 0;
  size_t decodedReadPos_ = 0;
};
