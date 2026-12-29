#pragma once

#include <Arduino.h>
#include <SPI.h>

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
#define TFT_SPI_FREQ 10000000UL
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
#define AUDIO_FRAMES_PER_CHUNK 256
#endif

#ifndef AUDIO_TASK_CORE
#define AUDIO_TASK_CORE 1
#endif

#ifndef AUDIO_TASK_PRIORITY
#define AUDIO_TASK_PRIORITY 4
#endif

#ifndef AUDIO_TASK_STACK_BYTES
#define AUDIO_TASK_STACK_BYTES 12288
#endif

// UI & input controls
#ifndef VISUALIZER_BARS
#define VISUALIZER_BARS 8
#endif

#ifndef UI_REFRESH_MS
#define UI_REFRESH_MS 60UL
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
