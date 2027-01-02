#pragma once

#include <stdint.h>

class CoverArt {
 public:
  static constexpr uint16_t kSize = 160;

  CoverArt();
  ~CoverArt();

  // Tries: 1) <song>.jpg/.jpeg, 2) folder cover.jpg/folder.jpg, 3) embedded MP3 ID3v2 APIC JPEG
  bool loadForAudioPath(const char* audioPath);
  void clear();

  bool hasCover() const { return hasCover_; }
  uint32_t revision() const { return revision_; }
  const uint16_t* rgb565Pixels() const { return pixels_; }
  uint8_t accentR() const { return accentR_; }
  uint8_t accentG() const { return accentG_; }
  uint8_t accentB() const { return accentB_; }
  uint16_t accentRgb565() const;

 private:
  bool decodeJpegFile(const char* jpgPath);
  bool decodeEmbeddedMp3Cover(const char* mp3Path);
  bool decodeJpegBuffer(const uint8_t* data, uint32_t len);
  void prepareTargetBuffer();
  void extractAccentColor();

  static bool tjpgCallback(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap);

  uint16_t* pixels_ = nullptr;
  bool hasCover_ = false;
  uint32_t revision_ = 0;
  uint8_t accentR_ = 255;
  uint8_t accentG_ = 149;
  uint8_t accentB_ = 48;
};
