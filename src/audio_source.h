#pragma once

#include <stddef.h>
#include <stdint.h>

class AudioSource {
 public:
  virtual ~AudioSource() = default;
  virtual uint16_t trackCount() const = 0;
  virtual const char* trackTitle(uint16_t index) const = 0;
  virtual uint32_t durationMs(uint16_t index) const = 0;
  virtual uint32_t sampleRate() const { return 44100; }
  virtual uint32_t bitrate() const { return 0; }
  virtual bool openTrack(uint16_t index) = 0;
  virtual bool seekToMs(uint32_t targetMs) {
    (void)targetMs;
    return false;
  }
  virtual uint32_t positionMs() const = 0;
  virtual size_t readFrames(int16_t* stereoOut, size_t maxFrames) = 0;
};
