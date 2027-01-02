#include "cover_art.h"

#include <Arduino.h>
#include <PNGdec.h>
#include <SD.h>
#include <TJpg_Decoder.h>
#include <new>
#include <stdlib.h>
#include <string.h>

namespace {

// 8 MB PSRAM easily buffers modern high-res FLAC/MP3 embedded covers (including 2–4 MB RGBA PNGs)
constexpr uint32_t kMaxEmbeddedCoverBytes = 4096U * 1024U;

struct DecodeTarget {
  uint16_t* dst = nullptr;
  uint16_t srcW = 0;
  uint16_t srcH = 0;
  uint16_t dstSize = CoverArt::kSize;
};

DecodeTarget g_target;

struct PngDecodeCtx {
  PNG* png = nullptr;
  uint16_t* dst = nullptr;
  uint16_t* lineBuf = nullptr;
  uint16_t srcW = 0;
  uint16_t srcH = 0;
  uint16_t dstSize = CoverArt::kSize;
};

uint32_t readSyncSafe32(const uint8_t* b) {
  return (static_cast<uint32_t>(b[0] & 0x7FU) << 21) |
         (static_cast<uint32_t>(b[1] & 0x7FU) << 14) |
         (static_cast<uint32_t>(b[2] & 0x7FU) << 7) |
         (static_cast<uint32_t>(b[3] & 0x7FU));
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

uint8_t* allocCoverBuf(size_t n) {
  if (n == 0) return nullptr;
  uint8_t* p = nullptr;
  if (psramFound()) {
    p = static_cast<uint8_t*>(ps_malloc(n));
  }
  if (p == nullptr) {
    p = static_cast<uint8_t*>(malloc(n));
  }
  return p;
}

bool isJpegMagic(const uint8_t* d, size_t len) {
  return d != nullptr && len >= 3U && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF;
}

bool isPngMagic(const uint8_t* d, size_t len) {
  return d != nullptr && len >= 4U && d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47;
}

int pngDrawCallback(PNGDRAW* pDraw) {
  auto* ctx = static_cast<PngDecodeCtx*>(pDraw->pUser);
  if (ctx == nullptr || ctx->png == nullptr || ctx->dst == nullptr ||
      ctx->lineBuf == nullptr || ctx->srcW == 0 || ctx->srcH == 0) {
    return 0;
  }

  const int sy = pDraw->y;
  const uint16_t dsz = ctx->dstSize;
  const uint16_t dyStart = static_cast<uint16_t>((static_cast<uint32_t>(sy) * dsz) / ctx->srcH);
  uint16_t dyEnd = static_cast<uint16_t>(((static_cast<uint32_t>(sy + 1) * dsz) + ctx->srcH - 1U) / ctx->srcH);
  if (dyEnd > dsz) dyEnd = dsz;

  // Skip RGB565 conversion on scanlines that don't map to any destination row (huge speedup!)
  bool needed = false;
  for (uint16_t dy = dyStart; dy < dyEnd; ++dy) {
    if (static_cast<int>((static_cast<uint32_t>(dy) * ctx->srcH) / dsz) == sy) {
      needed = true;
      break;
    }
  }
  if (!needed) return 1;

  ctx->png->getLineAsRGB565(pDraw, ctx->lineBuf, PNG_RGB565_LITTLE_ENDIAN, 0x00000000);
  const uint16_t lineW = static_cast<uint16_t>(pDraw->iWidth);

  for (uint16_t dy = dyStart; dy < dyEnd; ++dy) {
    if (static_cast<int>((static_cast<uint32_t>(dy) * ctx->srcH) / dsz) != sy) continue;
    uint16_t* dstRow = ctx->dst + static_cast<size_t>(dy) * dsz;
    for (uint16_t dx = 0; dx < dsz; ++dx) {
      uint16_t sx = static_cast<uint16_t>((static_cast<uint32_t>(dx) * ctx->srcW) / dsz);
      if (sx >= lineW) sx = lineW - 1U;
      dstRow[dx] = ctx->lineBuf[sx];
    }
  }
  return 1;
}

bool readRawImageFile(const char* path, const char* mime, CoverRawData& out, uint32_t maxBytes) {
  if (!SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    return false;
  }
  const size_t sz = f.size();
  if (sz < 32 || sz > maxBytes) {
    f.close();
    return false;
  }
  uint8_t* buf = allocCoverBuf(sz);
  if (buf == nullptr) {
    f.close();
    return false;
  }
  const size_t got = f.read(buf, sz);
  f.close();
  if (got != sz) {
    free(buf);
    return false;
  }
  out.data = buf;
  out.length = static_cast<uint32_t>(got);
  if (isPngMagic(buf, got)) {
    snprintf(out.mime, sizeof(out.mime), "image/png");
  } else if (isJpegMagic(buf, got)) {
    snprintf(out.mime, sizeof(out.mime), "image/jpeg");
  } else {
    snprintf(out.mime, sizeof(out.mime), "%s", mime);
  }
  return true;
}

bool extractEmbeddedMp3Raw(const char* mp3Path, CoverRawData& out, uint32_t maxBytes) {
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
    if (frameHdr[0] == 0) break;

    const uint32_t frameSize = (verMajor == 4) ? readSyncSafe32(frameHdr + 4) : readBe32(frameHdr + 4);
    const uint32_t frameStart = static_cast<uint32_t>(f.position());
    if (frameSize == 0 || frameStart + frameSize > tagEnd) break;

    if (memcmp(frameHdr, "APIC", 4) == 0 && frameSize <= maxBytes + 1024U) {
      uint8_t* frameBuf = allocCoverBuf(frameSize);
      if (frameBuf != nullptr) {
        const size_t got = f.read(frameBuf, frameSize);
        for (size_t i = 0; i + 4 < got; ++i) {
          const bool isJpg = isJpegMagic(frameBuf + i, got - i);
          const bool isPng = isPngMagic(frameBuf + i, got - i);
          if (isJpg || isPng) {
            const uint32_t imgLen = static_cast<uint32_t>(got - i);
            if (imgLen >= 32U && imgLen <= maxBytes) {
              uint8_t* img = allocCoverBuf(imgLen);
              if (img != nullptr) {
                memcpy(img, frameBuf + i, imgLen);
                out.data = img;
                out.length = imgLen;
                snprintf(out.mime, sizeof(out.mime), "%s", isPng ? "image/png" : "image/jpeg");
                ok = true;
              }
            }
            break;
          }
        }
        free(frameBuf);
      }
      if (ok) break;
    }

    f.seek(frameStart + frameSize);
  }

  f.close();
  return ok;
}

bool extractEmbeddedFlacRaw(const char* flacPath, CoverRawData& out, uint32_t maxBytes) {
  File f = SD.open(flacPath, FILE_READ);
  if (!f) return false;

  uint8_t magic[4]{};
  if (f.read(magic, 4) != 4) {
    f.close();
    return false;
  }

  // Some taggers prepend an ID3v2 block before the "fLaC" stream marker
  if (magic[0] == 'I' && magic[1] == 'D' && magic[2] == '3') {
    uint8_t rest[6]{};
    if (f.read(rest, 6) != 6) {
      f.close();
      return false;
    }
    const uint32_t id3Len = readSyncSafe32(rest + 2);
    if (!f.seek(10U + id3Len) || f.read(magic, 4) != 4) {
      f.close();
      return false;
    }
  }

  if (memcmp(magic, "fLaC", 4) != 0) {
    f.close();
    return false;
  }

  // Scan all metadata blocks; prefer picType == 3 (Front Cover) if multiple pictures exist
  uint32_t bestOffset = 0;
  uint32_t bestLen = 0;
  uint32_t bestPicType = 0xFFFFFFFFU;
  char bestMimeHint[32]{};

  while (true) {
    uint8_t blkHdr[4]{};
    if (f.read(blkHdr, 4) != 4) break;
    const bool isLast = (blkHdr[0] & 0x80U) != 0;
    const uint8_t blkType = blkHdr[0] & 0x7FU;
    const uint32_t blkLen = (static_cast<uint32_t>(blkHdr[1]) << 16) |
                            (static_cast<uint32_t>(blkHdr[2]) << 8) |
                            static_cast<uint32_t>(blkHdr[3]);
    const uint32_t blkStart = static_cast<uint32_t>(f.position());

    if (blkType == 6U && blkLen > 32U && blkLen <= maxBytes + 4096U) {
      // METADATA_BLOCK_PICTURE
      uint8_t hdr[8]{};
      if (f.read(hdr, 8) == 8) {
        const uint32_t picType = readBe32(hdr);
        const uint32_t mimeLen = readBe32(hdr + 4);
        if (mimeLen < 64U) {
          char mimeBuf[64]{};
          const bool mimeOk = (mimeLen == 0) ||
                              (f.read(reinterpret_cast<uint8_t*>(mimeBuf), mimeLen) == mimeLen);
          mimeBuf[mimeLen] = '\0';
          if (mimeOk && strcmp(mimeBuf, "-->") != 0) {
            uint8_t descLenBuf[4]{};
            if (f.read(descLenBuf, 4) == 4) {
              const uint32_t descLen = readBe32(descLenBuf);
              const uint32_t skipAfterDesc = descLen + 16U;  // desc + w/h/depth/colors
              if (f.seek(f.position() + skipAfterDesc)) {
                uint8_t dataLenBuf[4]{};
                if (f.read(dataLenBuf, 4) == 4) {
                  const uint32_t dataLen = readBe32(dataLenBuf);
                  const uint32_t dataPos = static_cast<uint32_t>(f.position());
                  if (dataLen >= 32U && dataLen <= maxBytes &&
                      (dataPos + dataLen) <= (blkStart + blkLen)) {
                    const bool better = (bestLen == 0) || (picType == 3U && bestPicType != 3U);
                    if (better) {
                      bestOffset = dataPos;
                      bestLen = dataLen;
                      bestPicType = picType;
                      snprintf(bestMimeHint, sizeof(bestMimeHint), "%s", mimeBuf);
                    }
                  }
                }
              }
            }
          }
        }
      }
      if (bestPicType == 3U) break;
    }

    if (isLast) break;
    if (!f.seek(blkStart + blkLen)) break;
  }

  bool ok = false;
  if (bestLen > 0 && f.seek(bestOffset)) {
    uint8_t* img = allocCoverBuf(bestLen);
    if (img != nullptr) {
      if (f.read(img, bestLen) == bestLen) {
        out.data = img;
        out.length = bestLen;
        if (isPngMagic(img, bestLen) ||
            strstr(bestMimeHint, "png") != nullptr || strstr(bestMimeHint, "PNG") != nullptr) {
          snprintf(out.mime, sizeof(out.mime), "image/png");
        } else {
          snprintf(out.mime, sizeof(out.mime), "image/jpeg");
        }
        ok = true;
      } else {
        free(img);
      }
    }
  }

  f.close();
  return ok;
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
    Serial.printf("[COVER] Loaded JPEG file %s (%ux%u, scale=1/%u)\n",
                  jpgPath, static_cast<unsigned>(rawW), static_cast<unsigned>(rawH),
                  static_cast<unsigned>(scale));
    return true;
  }
  return false;
}

bool CoverArt::decodePngFile(const char* pngPath) {
  CoverRawData raw{};
  if (!readRawImageFile(pngPath, "image/png", raw, kMaxEmbeddedCoverBytes)) {
    return false;
  }
  const bool ok = decodePngBuffer(raw.data, raw.length);
  if (raw.data != nullptr) free(raw.data);
  return ok;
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
    Serial.printf("[COVER] Loaded embedded JPEG (%ux%u, %lu bytes, scale=1/%u)\n",
                  static_cast<unsigned>(rawW), static_cast<unsigned>(rawH),
                  static_cast<unsigned long>(len), static_cast<unsigned>(scale));
    return true;
  }
  return false;
}

bool CoverArt::decodePngBuffer(const uint8_t* data, uint32_t len) {
  if (data == nullptr || len < 32 || !isPngMagic(data, len)) return false;

  prepareTargetBuffer();
  if (pixels_ == nullptr) return false;

  // Allocate PNG (~52 KB) and scanline RGB565 buffer strictly in PSRAM (zero internal DRAM!)
  void* pngMem = allocCoverBuf(sizeof(PNG));
  if (pngMem == nullptr) return false;
  PNG* png = new (pngMem) PNG();

  bool ok = false;
  const int rc = png->openRAM(const_cast<uint8_t*>(data), static_cast<int>(len), pngDrawCallback);
  if (rc == PNG_SUCCESS) {
    const int w = png->getWidth();
    const int h = png->getHeight();
    if (w > 0 && h > 0 && w <= 2048 && h <= 4096) {
      uint16_t* lineBuf = reinterpret_cast<uint16_t*>(allocCoverBuf(static_cast<size_t>(w) * sizeof(uint16_t)));
      if (lineBuf != nullptr) {
        PngDecodeCtx ctx{};
        ctx.png = png;
        ctx.dst = pixels_;
        ctx.lineBuf = lineBuf;
        ctx.srcW = static_cast<uint16_t>(w);
        ctx.srcH = static_cast<uint16_t>(h);
        ctx.dstSize = kSize;
        if (png->decode(&ctx, 0) == PNG_SUCCESS) {
          hasCover_ = true;
          ++revision_;
          extractAccentColor();
          Serial.printf("[COVER] Loaded PNG (%dx%d, %lu bytes)\n",
                        w, h, static_cast<unsigned long>(len));
          ok = true;
        }
        free(lineBuf);
      }
    }
    png->close();
  }

  png->~PNG();
  free(pngMem);
  return ok;
}

bool CoverArt::decodeRawBuffer(const uint8_t* data, uint32_t len, const char* mime) {
  if (data == nullptr || len < 32) return false;
  if (isPngMagic(data, len) || (mime != nullptr && strstr(mime, "png") != nullptr)) {
    return decodePngBuffer(data, len);
  }
  return decodeJpegBuffer(data, len);
}

bool CoverArt::loadForAudioPath(const char* audioPath) {
  clear();
  if (audioPath == nullptr || audioPath[0] == '\0') {
    return false;
  }

  const char* dot = strrchr(audioPath, '.');
  const size_t stemLen = (dot != nullptr) ? static_cast<size_t>(dot - audioPath) : strlen(audioPath);

  // 1. Same-name cover image: <song>.jpg / .jpeg / .png
  static const char* const kTrackJpgs[] = {".jpg", ".jpeg", ".JPG", ".JPEG"};
  for (const char* ext : kTrackJpgs) {
    String p;
    p.reserve(stemLen + 6U);
    p.concat(audioPath, stemLen);
    p += ext;
    if (decodeJpegFile(p.c_str())) return true;
  }
  static const char* const kTrackPngs[] = {".png", ".PNG"};
  for (const char* ext : kTrackPngs) {
    String p;
    p.reserve(stemLen + 6U);
    p.concat(audioPath, stemLen);
    p += ext;
    if (decodePngFile(p.c_str())) return true;
  }

  // 2. Folder-level album cover: cover / folder / front / album (.jpg / .png)
  const char* slash = strrchr(audioPath, '/');
  const size_t dirLen = (slash != nullptr) ? static_cast<size_t>(slash - audioPath + 1) : 0U;
  static const char* const kFolderJpgs[] = {
      "cover.jpg", "Cover.jpg", "COVER.JPG",
      "folder.jpg", "Folder.jpg", "front.jpg", "album.jpg",
  };
  for (const char* name : kFolderJpgs) {
    String p;
    p.reserve(dirLen + 16U);
    if (dirLen > 0) p.concat(audioPath, dirLen);
    else p += "/";
    p += name;
    if (decodeJpegFile(p.c_str())) return true;
  }
  static const char* const kFolderPngs[] = {
      "cover.png", "Cover.png", "folder.png", "front.png", "album.png",
  };
  for (const char* name : kFolderPngs) {
    String p;
    p.reserve(dirLen + 16U);
    if (dirLen > 0) p.concat(audioPath, dirLen);
    else p += "/";
    p += name;
    if (decodePngFile(p.c_str())) return true;
  }

  // 3. Embedded ID3v2 APIC (MP3) or METADATA_BLOCK_PICTURE (FLAC), JPEG & PNG up to 2 MB
  CoverRawData raw{};
  if (extractEmbeddedMp3Raw(audioPath, raw, kMaxEmbeddedCoverBytes) ||
      extractEmbeddedFlacRaw(audioPath, raw, kMaxEmbeddedCoverBytes)) {
    const bool ok = decodeRawBuffer(raw.data, raw.length, raw.mime);
    if (raw.data != nullptr) free(raw.data);
    if (ok) return true;
  }

  return false;
}

bool CoverArt::extractRawCover(const char* audioPath, CoverRawData& out, uint32_t maxBytes) {
  out.data = nullptr;
  out.length = 0;
  snprintf(out.mime, sizeof(out.mime), "image/jpeg");
  if (audioPath == nullptr || audioPath[0] == '\0') {
    return false;
  }

  const char* dot = strrchr(audioPath, '.');
  const size_t stemLen = (dot != nullptr) ? static_cast<size_t>(dot - audioPath) : strlen(audioPath);

  struct ExtMime {
    const char* ext;
    const char* mime;
  };
  static const ExtMime kTrackExts[] = {
      {".jpg", "image/jpeg"}, {".jpeg", "image/jpeg"},
      {".JPG", "image/jpeg"}, {".JPEG", "image/jpeg"},
      {".png", "image/png"},  {".PNG", "image/png"},
  };
  for (const auto& em : kTrackExts) {
    String p;
    p.reserve(stemLen + 6U);
    p.concat(audioPath, stemLen);
    p += em.ext;
    if (readRawImageFile(p.c_str(), em.mime, out, maxBytes)) {
      return true;
    }
  }

  const char* slash = strrchr(audioPath, '/');
  const size_t dirLen = (slash != nullptr) ? static_cast<size_t>(slash - audioPath + 1) : 0U;
  static const ExtMime kFolderCovers[] = {
      {"cover.jpg", "image/jpeg"},  {"Cover.jpg", "image/jpeg"},
      {"COVER.JPG", "image/jpeg"},  {"folder.jpg", "image/jpeg"},
      {"Folder.jpg", "image/jpeg"}, {"front.jpg", "image/jpeg"},
      {"album.jpg", "image/jpeg"},  {"cover.png", "image/png"},
      {"Cover.png", "image/png"},   {"folder.png", "image/png"},
      {"front.png", "image/png"},   {"album.png", "image/png"},
  };
  for (const auto& fc : kFolderCovers) {
    String p;
    p.reserve(dirLen + 16U);
    if (dirLen > 0) p.concat(audioPath, dirLen);
    else p += "/";
    p += fc.ext;
    if (readRawImageFile(p.c_str(), fc.mime, out, maxBytes)) {
      return true;
    }
  }

  if (extractEmbeddedMp3Raw(audioPath, out, maxBytes)) {
    return true;
  }
  if (extractEmbeddedFlacRaw(audioPath, out, maxBytes)) {
    return true;
  }
  return false;
}
