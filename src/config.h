#pragma once

#include <Arduino.h>
#include <SPI.h>

#ifndef ESPUNE_DEVICE_NAME
#define ESPUNE_DEVICE_NAME "Espune"
#endif

#ifndef ESPUNE_FW_VERSION
#define ESPUNE_FW_VERSION "v1.0.0"
#endif

// ST7789 Display (verified hardware SPI wiring)
#ifndef TFT_SCLK
#define TFT_SCLK 12
#endif

#ifndef TFT_MOSI
#define TFT_MOSI 11
#endif

#ifndef TFT_RST
#define TFT_RST 14
#endif

#ifndef TFT_DC
#define TFT_DC 13
#endif

#ifndef TFT_CS
#define TFT_CS 10
#endif

#ifndef TFT_BLK
#define TFT_BLK 9
#endif

#ifndef TFT_WIDTH
#define TFT_WIDTH 240
#endif

#ifndef TFT_HEIGHT
#define TFT_HEIGHT 320
#endif

#ifndef TFT_ROTATION
#define TFT_ROTATION 0
#endif

#ifndef TFT_INVERT
#define TFT_INVERT true
#endif

#ifndef TFT_SPI_MODE
#define TFT_SPI_MODE SPI_MODE3
#endif

#ifndef TFT_SPI_FREQ
#define TFT_SPI_FREQ 80000000UL
#endif

// I2S DAC (MAX98357A / PCM5102A, standard Philips 16-bit 44.1 kHz stereo)
#ifndef I2S_BCLK
#define I2S_BCLK 4
#endif

#ifndef I2S_LRC
#define I2S_LRC 5
#endif

#ifndef I2S_DOUT
#define I2S_DOUT 6
#endif

// Audio engine parameters
#ifndef AUDIO_SAMPLE_RATE
#define AUDIO_SAMPLE_RATE 44100UL
#endif

#ifndef AUDIO_DEFAULT_VOLUME
#define AUDIO_DEFAULT_VOLUME 65
#endif

#ifndef AUDIO_VOLUME_STEP
#define AUDIO_VOLUME_STEP 5
#endif

#ifndef AUDIO_FRAMES_PER_CHUNK
#define AUDIO_FRAMES_PER_CHUNK 512
#endif

#ifndef AUDIO_TASK_CORE
#define AUDIO_TASK_CORE 1
#endif

#ifndef AUDIO_TASK_PRIORITY
#define AUDIO_TASK_PRIORITY 4
#endif

#ifndef AUDIO_TASK_STACK_BYTES
#define AUDIO_TASK_STACK_BYTES 16384
#endif

// UI & input controls
#ifndef VISUALIZER_BARS
#define VISUALIZER_BARS 8
#endif

#ifndef UI_REFRESH_MS
#define UI_REFRESH_MS 12UL
#endif

#ifndef BOOT_BTN_PIN
#define BOOT_BTN_PIN 0
#endif

#ifndef BOOT_DEBOUNCE_MS
#define BOOT_DEBOUNCE_MS 30UL
#endif

#ifndef BOOT_LONG_PRESS_MS
#define BOOT_LONG_PRESS_MS 800UL
#endif

// EC11 Rotary Encoder (V635A module, 3.3V Active LOW, 20 detents/rev)
#ifndef EC11_S1_PIN
#define EC11_S1_PIN 40  // CLK (Phase A)
#endif

#ifndef EC11_S2_PIN
#define EC11_S2_PIN 41  // DT (Phase B)
#endif

#ifndef EC11_KEY_PIN
#define EC11_KEY_PIN 39  // Push switch (Active LOW)
#endif

#ifndef ENCODER_INVERT_DIR
#define ENCODER_INVERT_DIR true
#endif

#ifndef EC11_PULSES_PER_DETENT
#define EC11_PULSES_PER_DETENT 4
#endif

#ifndef EC11_KEY_DEBOUNCE_MS
#define EC11_KEY_DEBOUNCE_MS 12UL
#endif

#ifndef EC11_KEY_LONG_PRESS_MS
#define EC11_KEY_LONG_PRESS_MS 380UL
#endif

// TF Card (HW-125 module on dedicated HSPI, separate from ST7789 SPI)
#ifndef SD_CS_PIN
#define SD_CS_PIN 16
#endif

#ifndef SD_SCK_PIN
#define SD_SCK_PIN 17
#endif

#ifndef SD_MOSI_PIN
#define SD_MOSI_PIN 18
#endif

#ifndef SD_MISO_PIN
#define SD_MISO_PIN 8
#endif

#ifndef SD_SPI_FREQ_HZ
#define SD_SPI_FREQ_HZ 10000000UL
#endif

#ifndef SD_SPI_FALLBACK_FREQ_HZ
#define SD_SPI_FALLBACK_FREQ_HZ 4000000UL
#endif

#ifndef SD_MAX_SCAN_DEPTH
#define SD_MAX_SCAN_DEPTH 10
#endif

#ifndef SD_MAX_TRACKS
#define SD_MAX_TRACKS 2048
#endif
