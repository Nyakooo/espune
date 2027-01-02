#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <stdint.h>
#include <string.h>

#include "config.h"

// Native ESP-IDF SPI2_HOST (FSPI) 80MHz Ping-Pong DMA driver for ST7789 (240x320).
// Eliminates Arduino SPI 64-byte FIFO polling completely and overlaps CPU byte-swap
// with hardware GDMA transfers. Also manages LEDC PWM backlight for low-power dimming.
class St7789Dma {
 public:
  St7789Dma() = default;

  ~St7789Dma() {
    for (int i = 0; i < 2; ++i) {
      if (dmaBuf_[i] != nullptr) {
        free(dmaBuf_[i]);
        dmaBuf_[i] = nullptr;
      }
    }
    if (dev_ != nullptr) {
      spi_bus_remove_device(dev_);
      dev_ = nullptr;
    }
  }

  bool begin() {
    // Configure DC and RST pins
    gpio_set_direction(static_cast<gpio_num_t>(TFT_DC), GPIO_MODE_OUTPUT);
    gpio_set_direction(static_cast<gpio_num_t>(TFT_RST), GPIO_MODE_OUTPUT);

    // Configure LEDC PWM backlight on TFT_BLK (5 kHz, 8-bit)
    ledcAttach(TFT_BLK, 5000, 8);
    setBrightness(100);

    // Hardware reset ST7789
    gpio_set_level(static_cast<gpio_num_t>(TFT_RST), 1);
    delay(10);
    gpio_set_level(static_cast<gpio_num_t>(TFT_RST), 0);
    delay(20);
    gpio_set_level(static_cast<gpio_num_t>(TFT_RST), 1);
    delay(120);

    // Initialize dedicated SPI2_HOST (FSPI) with GDMA
    spi_bus_config_t busCfg{};
    busCfg.mosi_io_num = TFT_MOSI;
    busCfg.miso_io_num = -1;
    busCfg.sclk_io_num = TFT_SCLK;
    busCfg.quadwp_io_num = -1;
    busCfg.quadhd_io_num = -1;
    busCfg.max_transfer_sz = TFT_WIDTH * kStripLines * 2 + 16;

    if (spi_bus_initialize(SPI2_HOST, &busCfg, SPI_DMA_CH_AUTO) != ESP_OK) {
      return false;
    }

    spi_device_interface_config_t devCfg{};
    devCfg.clock_speed_hz = static_cast<int>(TFT_SPI_FREQ);
    devCfg.mode = 3;  // SPI_MODE3 (verified for this ST7789 module)
    devCfg.spics_io_num = TFT_CS;
    devCfg.queue_size = 4;
    devCfg.flags = SPI_DEVICE_NO_DUMMY;

    if (spi_bus_add_device(SPI2_HOST, &devCfg, &dev_) != ESP_OK) {
      return false;
    }

    // Allocate dual 32-line internal SRAM DMA ping-pong buffers (15 KB x 2)
    const size_t stripBytes = static_cast<size_t>(TFT_WIDTH) * kStripLines * sizeof(uint16_t);
    for (int i = 0; i < 2; ++i) {
      dmaBuf_[i] = static_cast<uint16_t*>(
          heap_caps_malloc(stripBytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
      if (dmaBuf_[i] == nullptr) return false;
    }

    // Standard ST7789 240x320 initialization (matches Adafruit_ST7789 rot=0, invert=1)
    sendCmd(0x01);  // SWRESET
    delay(150);
    sendCmd(0x11);  // SLPOUT
    delay(20);
    const uint8_t colmod = 0x55;  // 16-bit RGB565
    sendCmdData(0x3A, &colmod, 1);
    delay(10);
    const uint8_t madctl = 0xC0;  // MX | MY | RGB (Rotation 0)
    sendCmdData(0x36, &madctl, 1);
    sendCmd(TFT_INVERT ? 0x21 : 0x20);  // INVON / INVOFF
    delay(10);
    sendCmd(0x13);  // NORON
    delay(10);
    sendCmd(0x29);  // DISPON
    delay(20);

    initialized_ = true;
    return true;
  }

  void setBrightness(uint8_t pct) {
    if (pct > 100) pct = 100;
    brightnessPct_ = pct;
    const uint32_t duty = (static_cast<uint32_t>(pct) * 255U) / 100U;
    ledcWrite(TFT_BLK, duty);
  }

  uint8_t brightness() const { return brightnessPct_; }
  bool isInitialized() const { return initialized_; }

  // Pushes a contiguous vertical band [yMin..yMax] from RGB565 framebuffer using
  // double-buffered 80MHz hardware GDMA (CPU byte-swaps strip N+1 while DMA sends strip N).
  void pushBand(const uint16_t* frameBuf, int16_t yMin, int16_t yMax) {
    if (!initialized_ || frameBuf == nullptr || yMax < yMin) return;

    // Set ST7789 address window [0..TFT_WIDTH-1, yMin..yMax]
    const uint8_t colData[4] = {
        0x00, 0x00,
        static_cast<uint8_t>((TFT_WIDTH - 1) >> 8),
        static_cast<uint8_t>((TFT_WIDTH - 1) & 0xFF),
    };
    const uint8_t rowData[4] = {
        static_cast<uint8_t>(yMin >> 8),
        static_cast<uint8_t>(yMin & 0xFF),
        static_cast<uint8_t>(yMax >> 8),
        static_cast<uint8_t>(yMax & 0xFF),
    };
    sendCmdData(0x2A, colData, 4);  // CASET
    sendCmdData(0x2B, rowData, 4);  // RASET
    sendCmd(0x2C);                  // RAMWR

    gpio_set_level(static_cast<gpio_num_t>(TFT_DC), 1);

    spi_transaction_t trans[2]{};
    int cur = 0;
    bool inflight = false;

    for (int16_t y = yMin; y <= yMax; y += kStripLines) {
      const int16_t lines = (y + kStripLines <= yMax + 1) ? kStripLines : (yMax + 1 - y);
      const size_t pixels = static_cast<size_t>(lines) * static_cast<size_t>(TFT_WIDTH);

      // Prepare current strip in dmaBuf_[cur] while previous strip is flying over DMA!
      const uint32_t* src32 = reinterpret_cast<const uint32_t*>(
          frameBuf + static_cast<size_t>(y) * static_cast<size_t>(TFT_WIDTH));
      uint32_t* dst32 = reinterpret_cast<uint32_t*>(dmaBuf_[cur]);
      const size_t pairs = pixels >> 1;
      for (size_t i = 0; i < pairs; ++i) {
        const uint32_t v = src32[i];
        dst32[i] = ((v & 0x00FF00FFU) << 8) | ((v & 0xFF00FF00U) >> 8);
      }

      // Wait for previous strip DMA before queueing if needed, keeping pipeline 1-deep
      if (inflight) {
        spi_transaction_t* ret = nullptr;
        spi_device_get_trans_result(dev_, &ret, portMAX_DELAY);
        inflight = false;
      }

      memset(&trans[cur], 0, sizeof(spi_transaction_t));
      trans[cur].length = pixels * 16U;  // bits
      trans[cur].tx_buffer = dmaBuf_[cur];
      spi_device_queue_trans(dev_, &trans[cur], portMAX_DELAY);
      inflight = true;
      cur ^= 1;
    }

    if (inflight) {
      spi_transaction_t* ret = nullptr;
      spi_device_get_trans_result(dev_, &ret, portMAX_DELAY);
    }
  }

 private:
  void sendCmd(uint8_t cmd) {
    gpio_set_level(static_cast<gpio_num_t>(TFT_DC), 0);
    spi_transaction_t t{};
    t.length = 8;
    t.tx_buffer = &cmd;
    spi_device_polling_transmit(dev_, &t);
  }

  void sendCmdData(uint8_t cmd, const uint8_t* data, size_t len) {
    sendCmd(cmd);
    if (data != nullptr && len > 0) {
      gpio_set_level(static_cast<gpio_num_t>(TFT_DC), 1);
      spi_transaction_t t{};
      t.length = len * 8U;
      t.tx_buffer = data;
      spi_device_polling_transmit(dev_, &t);
    }
  }

  static constexpr int16_t kStripLines = 32;
  spi_device_handle_t dev_ = nullptr;
  uint16_t* dmaBuf_[2] = {nullptr, nullptr};
  uint8_t brightnessPct_ = 100;
  bool initialized_ = false;
};
