#pragma once

#include <Adafruit_GFX.h>
#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

#include "st7789_dma.h"

// Ultra-fast 16-bit RGB565 offscreen framebuffer in 8MB PSRAM.
// Uses 32-bit word writes, shift-based alpha blending, and 32-line internal SRAM DMA
// transfers at 80MHz SPI for buttery-smooth 40-50 FPS full-screen animation.
class PsramCanvas16 : public Adafruit_GFX {
 public:
  PsramCanvas16(int16_t w, int16_t h) : Adafruit_GFX(w, h) {}

  ~PsramCanvas16() override {
    if (buf_ != nullptr) {
      free(buf_);
      buf_ = nullptr;
    }
    if (prevBuf_ != nullptr) {
      free(prevBuf_);
      prevBuf_ = nullptr;
    }
  }

  bool begin() {
    if (buf_ != nullptr) return true;
    const size_t bytes = static_cast<size_t>(WIDTH) * static_cast<size_t>(HEIGHT) * sizeof(uint16_t);
    if (psramFound()) {
      buf_ = static_cast<uint16_t*>(ps_malloc(bytes));
      prevBuf_ = static_cast<uint16_t*>(ps_malloc(bytes));
      usingPsram_ = (buf_ != nullptr);
    }
    if (buf_ == nullptr) {
      buf_ = static_cast<uint16_t*>(malloc(bytes));
      usingPsram_ = false;
    }
    if (buf_ != nullptr) {
      memset(buf_, 0, bytes);
    }
    if (prevBuf_ != nullptr) {
      memset(prevBuf_, 0xFF, bytes);  // Force full first frame push
    }
    return buf_ != nullptr;
  }

  void invalidateAll() {
    if (prevBuf_ != nullptr) {
      memset(prevBuf_, 0xFF, static_cast<size_t>(_width) * _height * sizeof(uint16_t));
    }
  }

  bool isReady() const { return buf_ != nullptr; }
  bool usingPsram() const { return usingPsram_; }
  uint16_t* buffer() { return buf_; }

  static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8U) << 8) | ((g & 0xFCU) << 3) | (b >> 3));
  }

  static inline uint16_t blend565(uint16_t bg, uint16_t fg, uint8_t alpha) {
    if (alpha == 0) return bg;
    if (alpha >= 250) return fg;
    const uint32_t a = alpha;
    const uint32_t inv = 256U - a;
    const uint32_t r = (((bg >> 11) & 0x1FU) * inv + ((fg >> 11) & 0x1FU) * a) >> 8;
    const uint32_t g = (((bg >> 5) & 0x3FU) * inv + ((fg >> 5) & 0x3FU) * a) >> 8;
    const uint32_t b = ((bg & 0x1FU) * inv + (fg & 0x1FU) * a) >> 8;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
  }

  static inline void fillSpan16(uint16_t* dst, int16_t count, uint16_t color) {
    if (count <= 0) return;
    if ((reinterpret_cast<uintptr_t>(dst) & 2U) != 0U) {
      *dst++ = color;
      --count;
    }
    const uint32_t c32 = (static_cast<uint32_t>(color) << 16) | color;
    uint32_t* dst32 = reinterpret_cast<uint32_t*>(dst);
    int16_t pairs = count >> 1;
    while (pairs-- > 0) {
      *dst32++ = c32;
    }
    if ((count & 1) != 0) {
      *reinterpret_cast<uint16_t*>(dst32) = color;
    }
  }

  void drawPixel(int16_t x, int16_t y, uint16_t color) override {
    if (buf_ == nullptr || x < 0 || y < 0 || x >= _width || y >= _height) return;
    buf_[static_cast<size_t>(y) * _width + static_cast<size_t>(x)] = color;
  }

  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override {
    if (buf_ == nullptr || y < 0 || y >= _height || w <= 0) return;
    int16_t x0 = (x < 0) ? 0 : x;
    int16_t x1 = (x + w > _width) ? _width : (x + w);
    if (x0 >= x1) return;
    fillSpan16(buf_ + static_cast<size_t>(y) * _width + x0, x1 - x0, color);
  }

  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override {
    if (buf_ == nullptr || x < 0 || x >= _width || h <= 0) return;
    int16_t y0 = (y < 0) ? 0 : y;
    int16_t y1 = (y + h > _height) ? _height : (y + h);
    if (y0 >= y1) return;
    uint16_t* dst = buf_ + static_cast<size_t>(y0) * _width + x;
    for (int16_t j = y0; j < y1; ++j) {
      *dst = color;
      dst += _width;
    }
  }

  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
    if (buf_ == nullptr || w <= 0 || h <= 0) return;
    int16_t x0 = x < 0 ? 0 : x;
    int16_t y0 = y < 0 ? 0 : y;
    int16_t x1 = (x + w > _width) ? _width : (x + w);
    int16_t y1 = (y + h > _height) ? _height : (y + h);
    if (x0 >= x1 || y0 >= y1) return;
    const int16_t span = x1 - x0;
    for (int16_t j = y0; j < y1; ++j) {
      fillSpan16(buf_ + static_cast<size_t>(j) * _width + x0, span, color);
    }
  }

  void fillScreen(uint16_t color) override {
    if (buf_ == nullptr) return;
    const size_t n = static_cast<size_t>(_width) * static_cast<size_t>(_height);
    if (color == 0) {
      memset(buf_, 0, n * sizeof(uint16_t));
      return;
    }
    const uint32_t c32 = (static_cast<uint32_t>(color) << 16) | color;
    uint32_t* dst32 = reinterpret_cast<uint32_t*>(buf_);
    const size_t pairs = n >> 1;
    for (size_t i = 0; i < pairs; ++i) dst32[i] = c32;
  }

  void fillAlphaRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t r,
                          uint16_t fgColor, uint8_t alpha) {
    if (buf_ == nullptr || w <= 0 || h <= 0 || alpha == 0) return;
    if (r < 0) r = 0;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > 24) r = 24;

    int16_t insets[25];
    const int32_t r2 = static_cast<int32_t>(r) * r;
    int32_t dx = r;
    for (int16_t dy = 0; dy <= r; ++dy) {
      while (dx > 0 && (dx * dx + dy * dy) > r2) --dx;
      insets[dy] = r - static_cast<int16_t>(dx);
    }

    const int16_t yStart = (y < 0) ? 0 : y;
    const int16_t yEnd = (y + h > _height) ? _height : (y + h);

    for (int16_t py = yStart; py < yEnd; ++py) {
      int16_t inset = 0;
      if (py < y + r) {
        inset = insets[(y + r) - py];
      } else if (py >= y + h - r) {
        inset = insets[py - (y + h - r - 1)];
      }

      int16_t xStart = x + inset;
      int16_t xEnd = x + w - inset;
      if (xStart < 0) xStart = 0;
      if (xEnd > _width) xEnd = _width;
      if (xStart >= xEnd) continue;

      uint16_t* row = buf_ + static_cast<size_t>(py) * _width;
      if (alpha >= 250) {
        fillSpan16(row + xStart, xEnd - xStart, fgColor);
      } else {
        for (int16_t px = xStart; px < xEnd; ++px) {
          row[px] = blend565(row[px], fgColor, alpha);
        }
      }
    }
  }

  // Smart dirty-band push over native ESP-IDF 80MHz Ping-Pong GDMA.
  uint16_t pushToDisplay(St7789Dma& display) {
    if (buf_ == nullptr) return 0;

    int16_t yMin = 0;
    int16_t yMax = _height - 1;

    if (prevBuf_ != nullptr) {
      const size_t rowBytes = static_cast<size_t>(_width) * sizeof(uint16_t);
      yMin = _height;
      yMax = -1;
      for (int16_t y = 0; y < _height; ++y) {
        const size_t off = static_cast<size_t>(y) * static_cast<size_t>(_width);
        if (memcmp(buf_ + off, prevBuf_ + off, rowBytes) != 0) {
          if (y < yMin) yMin = y;
          yMax = y;
        }
      }
      if (yMax < yMin) {
        return 0;  // Identical frame — zero SPI traffic!
      }
      const size_t bandOff = static_cast<size_t>(yMin) * static_cast<size_t>(_width);
      const size_t bandBytes = static_cast<size_t>(yMax - yMin + 1) * rowBytes;
      memcpy(prevBuf_ + bandOff, buf_ + bandOff, bandBytes);
    }

    display.pushBand(buf_, yMin, yMax);
    return static_cast<uint16_t>(yMax - yMin + 1);
  }

 private:
  uint16_t* buf_ = nullptr;
  uint16_t* prevBuf_ = nullptr;
  bool usingPsram_ = false;
};
