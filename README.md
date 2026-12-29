# Espune

基于 `ESP32-S3` + `PCM5102A` + `ST7789` 的便携 MP3 音乐播放器，内置从 Termune 移植的实时「空间 3D」音效与频谱界面。

![Espune 实物运行封面](docs/assets/cover.jpg)

## 功能特性

- **板载 Flash 实时解码**：通过 16 MB Flash 的 LittleFS 分区存储 MP3 文件，由 Arduino-ESP32 内置 Helix 解码器（`mp3dec.h`）实时流式解码 44.1 kHz 立体声。
- **空间 3D 实时音效**：完整复刻 Termune 的「空间 3D」DSP 链路（1.468x 输入增益、4 段 RBJ 均衡、24 ms 右声道延时、立体声峰值压缩与 0.98 峰值限幅），支持与原声 5 ms 无爆音实时切换对比。
- **零闪烁频谱界面**：驱动 `240x320` ST7789 屏幕，仅对变动区域做局部增量重绘，包含播放状态、音量、曲目编号、当前音效标签、长歌名居中换行、8 频段 Goertzel 实时电平柱与进度条。
- **双核解耦架构**：Core 1 独占音频解码、DSP 处理与 I2S DMA 写入；Core 0 负责按键、串口与屏幕刷新，两者通过 FreeRTOS 命令队列和临界区快照解耦，刷屏不卡音。

## 硬件清单与接线

- 主控：`ESP32-S3-DevKitC-1`（16 MB Flash）
- 屏幕：ST7789 SPI TFT（`240x320`）
- DAC：PCM5102A I2S 音频模块（3.5 mm 立体声输出）

全部引脚定义集中在 `src/config.h`，可按实物自行修改。

### ST7789 接线

| ST7789 引脚 | ESP32-S3 引脚 | 说明 |
| --- | --- | --- |
| `VCC` | `3V3` | 3.3V 供电，禁止接 5V |
| `GND` | `GND` | 电源地 |
| `SCL` | `GPIO 12` | 硬件 SPI `SCLK` |
| `SDA` | `GPIO 11` | 硬件 SPI `MOSI` |
| `RES` | `GPIO 14` | 屏幕复位 |
| `DC` | `GPIO 13` | 数据/命令切换 |
| `CS` | `GPIO 10` | 片选 |
| `BLK` | `GPIO 9` | 背光控制，高电平点亮 |

### PCM5102A 接线

| PCM5102A 引脚 | ESP32-S3 引脚 | 说明 |
| --- | --- | --- |
| `VIN` | `3V3` | 电源正 |
| `GND` | `GND` | 与开发板共地 |
| `SCK` | `GND` | 接地以启用内部 PLL 时钟 |
| `BCK` | `GPIO 4` | I2S 位时钟 |
| `DIN` | `GPIO 6` | I2S 音频数据 |
| `LRCK` | `GPIO 5` | I2S 左右声道时钟 |

紫色 PCM5102A 小板通电前需先配置背面 `H1L` 到 `H4L` 四组焊盘（正面摆正文字，上排为 `H2L H1L`，下排为 `H4L H3L`，每组仅短接相邻 2 格，切勿 3 格全连）：

- `H3L`（`XSMT` 静音控制）：短接 **左 `H` + 中**（解除静音）
- `H4L`（`FMT` 数据格式）：短接 **中 + 右 `L`**（标准 Philips I2S）
- `H1L`（`FLT` 滤波模式）：短接 **中 + 右 `L`**
- `H2L`（`DEMP` 去加重）：短接 **中 + 右 `L`**

## 快速开始

1. 将 MP3 歌曲放入 `data/` 目录，并在 `src/main.cpp` 的 `kPlaylist` 中配置对应的文件名与显示标题。
2. 烧录 LittleFS 歌曲分区（默认分区表 `partitions_16mb.csv` 提供 13.88 MB 歌曲空间）：

	pio run -t uploadfs

3. 编译并烧录固件：

	pio run -t upload

4. 如需串口查看日志或键盘控制，打开 115200 波特率监视器：

	pio device monitor

## 按键与串口控制

- 板载 `BOOT` 键（`GPIO 0`）：
  - 短按：播放 / 暂停
  - 双击：切下一首
  - 长按（800 ms）：切换 `3D SPACE` / `ORIGINAL` 音效
- 串口控制（`115200` 波特率，单字符即时生效）：
  - `p` 或空格：播放 / 暂停
  - `n` / `b`：下一首 / 上一首
  - `r`：重头播放当前歌曲
  - `e`：切换 `3D SPACE` / `ORIGINAL` 音效
  - `+` / `-`：音量增减 5%
  - `t`：切换 440 Hz 纯正弦测试音
  - `h`：打印指令帮助与当前播放状态

## 目录结构

```text
├── partitions_16mb.csv   # 16 MB Flash 分区表（2 MB 应用 + 13.88 MB LittleFS）
├── platformio.ini        # PlatformIO 构建与烧录配置
├── data/                 # 本地 MP3 存放目录（音频文件由 .gitignore 忽略）
├── docs/assets/cover.jpg # README 封面图
└── src/
    ├── config.h          # 引脚、分辨率、采样率与默认参数
    ├── player_state.h    # Core 1 与 Core 0 共享的快照与命令类型
    ├── audio_source.h    # 音频源抽象接口
    ├── audio_mp3.h/.cpp  # LittleFS + Helix MP3 多曲目流式解码器
    ├── space3d_dsp.h/.cpp# 空间 3D 实时 DSP 与限幅器
    ├── audio_engine.h/.cpp # Core 1 I2S DMA 音频引擎与 Goertzel 频谱
    ├── player_ui.h/.cpp  # Core 0 ST7789 局部重绘界面
    └── main.cpp          # 初始化、按键状态机与串口控制
```
