#pragma once

#include <stddef.h>
#include <stdint.h>

class AudioSource {
 public:
  virtual ~AudioSource() = default;
  virtual uint8_t trackCount() const = 0;
  virtual const char* trackTitle(uint8_t index) const = 0;
  virtual uint32_t durationMs(uint8_t index) const = 0;
  virtual bool openTrack(uint8_t index) = 0;
  virtual uint32_t positionMs() const = 0;
  virtual size_t readFrames(int16_t* stereoOut, size_t maxFrames) = 0;
};
