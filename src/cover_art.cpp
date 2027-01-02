#include "cover_art.h"

#include <Arduino.h>
#include <SD.h>
#include <TJpg_Decoder.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr uint32_t kMaxEmbeddedJpegBytes = 96U * 1024U;

struct DecodeTarget {
  uint16_t* dst = nullptr;
  uint16_t srcW = 0;
  uint16_t srcH = 0;
  uint16_t dstSize = CoverArt::kSize;
};

DecodeTarget g_target;

uint32_t readSyncSafe32(const uint8_t* b) {
  return (static_cast<uint32_t>(b[0] & 0x7FU) << 21) |
         (static_cast<uint32_t>(b[1] & 0x7FU) << 14) |
         (static_cast<uint32_t>(b[2] & 0x7FU) << 7) |
         static_cast<uint32_t>(b[3] & 0x7FU);
}

uint32_t readBe32(const uint8_t* b) {
  return (static_cast<uint32_t>(b[0]) << 24) |
         (static_cast<uint32_t>(b[1]) << 16) |
         (static_cast<uint32_t>(b[2]) << 8) |
         static_cast<uint32_t>(b[3]);
}

uint8_t chooseJpgScale(uint16_t w, uint16_t h) {
  const uint16_t m = (w > h) ? w : h;
  if (m >= CoverArt::kSize * 8U) return 8;
  if (m >= CoverArt::kSize * 4U) return 4;
  if (m >= CoverArt::kSize * 2U) return 2;
  return 1;
}

}  // namespace

CoverArt::CoverArt() = default;

CoverArt::~CoverArt() {
  if (pixels_ != nullptr) {
    free(pixels_);
    pixels_ = nullptr;
  }
}

void CoverArt::clear() {
  hasCover_ = false;
  ++revision_;
  accentR_ = 255;
  accentG_ = 149;
  accentB_ = 48;
}

uint16_t CoverArt::accentRgb565() const {
  return static_cast<uint16_t>(((accentR_ & 0xF8U) << 8) |
                               ((accentG_ & 0xFCU) << 3) |
                               (accentB_ >> 3));
}

void CoverArt::extractAccentColor() {
  if (!hasCover_ || pixels_ == nullptr) {
    accentR_ = 255;
    accentG_ = 149;
    accentB_ = 48;
    return;
  }

  uint64_t sumR = 0;
  uint64_t sumG = 0;
  uint64_t sumB = 0;
  uint64_t weightSum = 0;

  for (uint16_t y = 4; y < kSize - 4; y += 4) {
    const uint16_t* row = pixels_ + static_cast<size_t>(y) * kSize;
    for (uint16_t x = 4; x < kSize - 4; x += 4) {
      const uint16_t c = row[x];
      const uint32_t r = ((c >> 11) & 0x1FU) * 255U / 31U;
      const uint32_t g = ((c >> 5) & 0x3FU) * 255U / 63U;
      const uint32_t b = (c & 0x1FU) * 255U / 31U;
      const uint32_t mx = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
      const uint32_t mn = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
      if (mx < 40U) continue;
      const uint32_t sat = mx - mn;
      const uint32_t w = 1U + (sat * sat) / 128U;
      sumR += r * w;
      sumG += g * w;
      sumB += b * w;
      weightSum += w;
    }
  }

  if (weightSum == 0) {
    accentR_ = 120;
    accentG_ = 165;
    accentB_ = 255;
    return;
  }

  uint32_t r = static_cast<uint32_t>(sumR / weightSum);
  uint32_t g = static_cast<uint32_t>(sumG / weightSum);
  uint32_t b = static_cast<uint32_t>(sumB / weightSum);
  const uint32_t mx = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
  if (mx > 0 && mx < 210U) {
    r = (r * 220U) / mx;
    g = (g * 220U) / mx;
    b = (b * 220U) / mx;
  }
  accentR_ = static_cast<uint8_t>(r > 255U ? 255U : r);
  accentG_ = static_cast<uint8_t>(g > 255U ? 255U : g);
  accentB_ = static_cast<uint8_t>(b > 255U ? 255U : b);
}

void CoverArt::prepareTargetBuffer() {
  if (pixels_ == nullptr) {
    const size_t bytes = static_cast<size_t>(kSize) * kSize * sizeof(uint16_t);
    if (psramFound()) {
      pixels_ = static_cast<uint16_t*>(ps_malloc(bytes));
    }
    if (pixels_ == nullptr) {
      pixels_ = static_cast<uint16_t*>(malloc(bytes));
    }
  }
  if (pixels_ != nullptr) {
    memset(pixels_, 0, static_cast<size_t>(kSize) * kSize * sizeof(uint16_t));
  }
}

bool CoverArt::tjpgCallback(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (g_target.dst == nullptr || g_target.srcW == 0 || g_target.srcH == 0) {
    return false;
  }

  // Nearest-neighbor map each target pixel that falls inside this decoded MCU block
  const uint16_t dsz = g_target.dstSize;
  const int32_t xEnd = x + static_cast<int32_t>(w);
  const int32_t yEnd = y + static_cast<int32_t>(h);

  const uint16_t dyStart = static_cast<uint16_t>((static_cast<uint32_t>(y > 0 ? y : 0) * dsz) / g_target.srcH);
  uint16_t dyEnd = static_cast<uint16_t>(((static_cast<uint32_t>(yEnd) * dsz) + g_target.srcH - 1U) / g_target.srcH);
  if (dyEnd > dsz) dyEnd = dsz;

  const uint16_t dxStart = static_cast<uint16_t>((static_cast<uint32_t>(x > 0 ? x : 0) * dsz) / g_target.srcW);
  uint16_t dxEnd = static_cast<uint16_t>(((static_cast<uint32_t>(xEnd) * dsz) + g_target.srcW - 1U) / g_target.srcW);
  if (dxEnd > dsz) dxEnd = dsz;

  for (uint16_t dy = dyStart; dy < dyEnd; ++dy) {
    const int32_t sy = static_cast<int32_t>((static_cast<uint32_t>(dy) * g_target.srcH) / dsz);
    if (sy < y || sy >= yEnd) continue;
    const uint16_t* srcRow = bitmap + static_cast<size_t>(sy - y) * w;
    uint16_t* dstRow = g_target.dst + static_cast<size_t>(dy) * dsz;
    for (uint16_t dx = dxStart; dx < dxEnd; ++dx) {
      const int32_t sx = static_cast<int32_t>((static_cast<uint32_t>(dx) * g_target.srcW) / dsz);
      if (sx < x || sx >= xEnd) continue;
      dstRow[dx] = srcRow[sx - x];
    }
  }
  return true;
}

bool CoverArt::decodeJpegFile(const char* jpgPath) {
  if (!SD.exists(jpgPath)) {
    return false;
  }

  prepareTargetBuffer();
  if (pixels_ == nullptr) return false;

  uint16_t rawW = 0;
  uint16_t rawH = 0;
  TJpgDec.setSwapBytes(false);
  TJpgDec.setCallback(tjpgCallback);
  if (TJpgDec.getSdJpgSize(&rawW, &rawH, jpgPath) != JDR_OK || rawW == 0 || rawH == 0) {
    return false;
  }

  const uint8_t scale = chooseJpgScale(rawW, rawH);
  TJpgDec.setJpgScale(scale);
  g_target.dst = pixels_;
  g_target.srcW = (rawW + scale - 1U) / scale;
  g_target.srcH = (rawH + scale - 1U) / scale;
  g_target.dstSize = kSize;

  if (TJpgDec.drawSdJpg(0, 0, jpgPath) == JDR_OK) {
    hasCover_ = true;
    ++revision_;
    extractAccentColor();
    Serial.printf("[COVER] Loaded file %s (%ux%u, scale=1/%u)\n",
                  jpgPath, static_cast<unsigned>(rawW), static_cast<unsigned>(rawH),
                  static_cast<unsigned>(scale));
    return true;
  }
  return false;
}

bool CoverArt::decodeJpegBuffer(const uint8_t* data, uint32_t len) {
  if (data == nullptr || len < 32) return false;

  prepareTargetBuffer();
  if (pixels_ == nullptr) return false;

  uint16_t rawW = 0;
  uint16_t rawH = 0;
  TJpgDec.setSwapBytes(false);
  TJpgDec.setCallback(tjpgCallback);
  if (TJpgDec.getJpgSize(&rawW, &rawH, data, len) != JDR_OK || rawW == 0 || rawH == 0) {
    return false;
  }

  const uint8_t scale = chooseJpgScale(rawW, rawH);
  TJpgDec.setJpgScale(scale);
  g_target.dst = pixels_;
  g_target.srcW = (rawW + scale - 1U) / scale;
  g_target.srcH = (rawH + scale - 1U) / scale;
  g_target.dstSize = kSize;

  if (TJpgDec.drawJpg(0, 0, data, len) == JDR_OK) {
    hasCover_ = true;
    ++revision_;
    extractAccentColor();
    Serial.printf("[COVER] Loaded embedded APIC JPEG (%ux%u, %lu bytes, scale=1/%u)\n",
                  static_cast<unsigned>(rawW), static_cast<unsigned>(rawH),
                  static_cast<unsigned long>(len), static_cast<unsigned>(scale));
    return true;
  }
  return false;
}

bool CoverArt::decodeEmbeddedMp3Cover(const char* mp3Path) {
  File f = SD.open(mp3Path, FILE_READ);
  if (!f) return false;

  uint8_t id3[10]{};
  if (f.read(id3, 10) != 10 || id3[0] != 'I' || id3[1] != 'D' || id3[2] != '3') {
    f.close();
    return false;
  }

  const uint8_t verMajor = id3[3];
  const uint32_t tagEnd = 10U + readSyncSafe32(id3 + 6);
  if (verMajor < 3 || verMajor > 4) {
    f.close();
    return false;
  }

  // Skip extended header if flag bit 6 is set
  if (id3[5] & 0x40U) {
    uint8_t extHdr[4]{};
    if (f.read(extHdr, 4) != 4) {
      f.close();
      return false;
    }
    const uint32_t extSize = (verMajor == 4) ? readSyncSafe32(extHdr) : readBe32(extHdr);
    if (extSize >= 4) {
      f.seek(f.position() + (extSize - 4));
    }
  }

  bool ok = false;
  while (f.position() + 10U <= tagEnd) {
    uint8_t frameHdr[10]{};
    if (f.read(frameHdr, 10) != 10) break;
    if (frameHdr[0] == 0) break;  // ID3 padding

    const uint32_t frameSize = (verMajor == 4) ? readSyncSafe32(frameHdr + 4) : readBe32(frameHdr + 4);
    const uint32_t frameStart = static_cast<uint32_t>(f.position());
    if (frameSize == 0 || frameStart + frameSize > tagEnd) break;

    if (memcmp(frameHdr, "APIC", 4) == 0 && frameSize <= kMaxEmbeddedJpegBytes + 128U) {
      uint8_t* frameBuf = static_cast<uint8_t*>(
          psramFound() ? ps_malloc(frameSize) : malloc(frameSize));
      if (frameBuf != nullptr) {
        const size_t got = f.read(frameBuf, frameSize);
        // Locate JPEG SOI marker (0xFF 0xD8 0xFF) inside APIC payload
        for (size_t i = 0; i + 3 < got; ++i) {
          if (frameBuf[i] == 0xFF && frameBuf[i + 1] == 0xD8 && frameBuf[i + 2] == 0xFF) {
            ok = decodeJpegBuffer(frameBuf + i, static_cast<uint32_t>(got - i));
            break;
          }
        }
        free(frameBuf);
      }
      break;
    }

    f.seek(frameStart + frameSize);
  }

  f.close();
  return ok;
}

bool CoverArt::loadForAudioPath(const char* audioPath) {
  clear();
  if (audioPath == nullptr || audioPath[0] == '\0') {
    return false;
  }

  const char* dot = strrchr(audioPath, '.');
  const size_t stemLen = (dot != nullptr) ? static_cast<size_t>(dot - audioPath) : strlen(audioPath);

  // 1. Same-name cover image: <song>.jpg / <song>.jpeg / <song>.JPG
  static const char* const kTrackExts[] = {".jpg", ".jpeg", ".JPG", ".JPEG"};
  for (const char* ext : kTrackExts) {
    String p;
    p.reserve(stemLen + 6U);
    p.concat(audioPath, stemLen);
    p += ext;
    if (decodeJpegFile(p.c_str())) {
      return true;
    }
  }

  // 2. Folder-level album cover: cover.jpg / folder.jpg / front.jpg
  const char* slash = strrchr(audioPath, '/');
  const size_t dirLen = (slash != nullptr) ? static_cast<size_t>(slash - audioPath + 1) : 0U;
  static const char* const kFolderCovers[] = {
      "cover.jpg", "Cover.jpg", "COVER.JPG",
      "folder.jpg", "Folder.jpg", "front.jpg", "album.jpg",
  };
  for (const char* name : kFolderCovers) {
    String p;
    p.reserve(dirLen + 16U);
    if (dirLen > 0) p.concat(audioPath, dirLen);
    else p += "/";
    p += name;
    if (decodeJpegFile(p.c_str())) {
      return true;
    }
  }

  // 3. Embedded ID3v2 APIC JPEG inside MP3
  if (decodeEmbeddedMp3Cover(audioPath)) {
    return true;
  }

  return false;
}
