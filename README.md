# Espune

ESP32-S3 pocket MP3 player with PCM5102 I2S DAC, ST7789 real-time spectrum UI, and 3D Space DSP.

## Features

- Streams 44.1 kHz MP3 files directly from 16 MB Flash (LittleFS) using the built-in Helix MP3 decoder (`mp3dec.h`).
- Runs `3D Space` real-time DSP ported from Termune on Core 1 (4-band RBJ EQ, 24 ms right-channel delay, stereo peak compressor, and 0.98 peak limiter) with click-free A/B toggle against Original.
- Renders a flicker-free `240x320` ST7789 interface on Core 0 with partial region redraws, 8-band Goertzel spectrum bars, track title wrapping, and progress bar.
- Decouples audio and display across both ESP32-S3 cores using a single-writer Core 1 engine, a FreeRTOS command queue, and a critical-section snapshot copy.

## Hardware

- MCU: `ESP32-S3-DevKitC-1` (16 MB Flash)
- Display: ST7789 SPI TFT (`240x320`)
- DAC: PCM5102A I2S module (3.5 mm stereo output)

### ST7789 wiring

| ST7789 | ESP32-S3 | Notes |
| --- | --- | --- |
| `VCC` | `3V3` | 3.3V only |
| `GND` | `GND` | Power ground |
| `SCL` | `GPIO 12` | Hardware SPI `SCLK` |
| `SDA` | `GPIO 11` | Hardware SPI `MOSI` |
| `RES` | `GPIO 14` | Reset |
| `DC` | `GPIO 13` | Data or command select |
| `CS` | `GPIO 10` | Chip select |
| `BLK` | `GPIO 9` | Backlight, active HIGH |

### PCM5102A wiring

| PCM5102A | ESP32-S3 | Notes |
| --- | --- | --- |
| `VIN` | `3V3` | Power supply |
| `GND` | `GND` | Common ground |
| `SCK` | `GND` | Enables internal PLL clock |
| `BCK` | `GPIO 4` | I2S bit clock |
| `DIN` | `GPIO 6` | I2S audio data |
| `LRCK` | `GPIO 5` | I2S word select |

Configure the 4 solder jumper pads on the back of the purple PCM5102A board before powering on (hold the board with `H2L H1L` on the top row and `H4L H3L` on the bottom row):

- `H3L` (`XSMT`): bridge center to `H` (unmute)
- `H4L` (`FMT`): bridge center to `L` (standard Philips I2S)
- `H1L` (`FLT`): bridge center to `L`
- `H2L` (`DEMP`): bridge center to `L`

Pin assignments live in `src/config.h`.

## Quick start

1. Place your MP3 files in `data/` and update `kPlaylist` in `src/main.cpp` to match their filenames and display titles.
2. Upload the LittleFS audio partition:

	pio run -t uploadfs

3. Build and upload the firmware:

	pio run -t upload

4. Open the serial monitor at `115200` baud if you want keyboard control:

	pio device monitor

## Controls

- `BOOT` button (`GPIO 0`):
  - Single press: Play or pause
  - Double press: Next track
  - Long press (800 ms): Toggle `3D SPACE` and `ORIGINAL`
- Serial (`115200` baud):
  - `p` or space: Play or pause
  - `n` / `b`: Next or previous track
  - `r`: Restart current track
  - `e`: Toggle `3D SPACE` and `ORIGINAL`
  - `+` / `-`: Volume up or down by 5%
  - `t`: Toggle 440 Hz sine test tone
  - `h`: Print help and current status
