# Espune

基于 `ESP32-S3` + `PCM5102A` + `ST7789` 的便携 MP3 音乐播放器，内置从 Termune 移植的实时「空间 3D」音效与频谱界面。

![Espune 实物运行封面](docs/assets/cover.jpg)

## 功能特性

- **板载 Flash 实时解码**：通过 16 MB Flash 的 LittleFS 分区存储 MP3 文件，由 Arduino-ESP32 内置 Helix 解码器（`mp3dec.h`）实时流式解码 44.1 kHz 立体声。
- **空间 3D 实时音效**：完整复刻 Termune 的「空间 3D」DSP 链路（1.468x 输入增益、4 段 RBJ 均衡、24 ms 右声道延时、立体声峰值压缩与 0.98 峰值限幅），支持与原声 5 ms 无爆音实时切换对比。
- **零闪烁频谱界面**：驱动 `240x320` ST7789 屏幕，仅对变动区域做局部增量重绘，包含播放状态、音量、曲目编号、当前音效标签、长歌名居中换行、8 频段 Goertzel 实时电平柱与进度条。
- **双核解耦架构**：Core 1 独占音频解码、DSP 处理与 I2S DMA 写入；Core 0 负责按键、串口与屏幕刷新，两者通过 FreeRTOS 命令队列和临界区快照解耦，刷屏不卡音。

## 硬件规格与品牌说明

| 组件 | 芯片品牌 / 参考型号 | 核心规格与电气要求 |
| --- | --- | --- |
| 主控开发板 | 乐鑫 **Espressif ESP32-S3-DevKitC-1**（N16R8 规格） | 芯片 `ESP32-S3 (QFN56, rev v0.2)`，双核 240 MHz；**16 MB** Quad SPI Flash（3.3V）；**8 MB** 片内 PSRAM（AP_3v3）；40 MHz 晶振；`UART/COM` 口板载南京沁恒 **WCH CH343** USB 转串口芯片（`1a86:55d3`） |
| 显示屏幕 | 矽创 **Sitronix ST7789** 驱动芯片（SPI TFT 裸屏模块） | 分辨率 `240 × 320`，RGB565 16-bit 彩色 IPS，8 针 4 线 SPI 接口；**3.3V** 供电与逻辑电平（禁止接 5V）；`SPI_MODE3`，10 MHz；`BLK` 高电平点亮背光 |
| 音频 DAC | 德州仪器 **Texas Instruments PCM5102A**（紫色 **GY-PCM5102** 小板） | 32-bit I2S 立体声 DAC，内置电荷泵与板载 3.3V LDO，带 3.5 mm TRS 耳机/线路输出口；本工程工作在 `44.1 kHz / 16-bit` 标准 Philips I2S；支持 3 线模式（`SCK` 接地启用内部 PLL） |

## 完整引脚连接总表

全部引脚宏定义集中在 `src/config.h`，以下为已实机验证的完整接线对应表。

| 所属模块 | 模块引脚 | ESP32-S3 引脚 | 信号类型 / 宏定义 | 接线规则与注意事项 |
| --- | --- | --- | --- | --- |
| ST7789 屏幕 | `VCC` | `3V3` | 电源正 | 必须接 3.3V，切勿接 5V |
| ST7789 屏幕 | `GND` | `GND` | 电源地 | 与主控共地 |
| ST7789 屏幕 | `SCL` | `GPIO 12` | `TFT_SCLK`（硬件 SPI 时钟） | 硬件 SPI FSPI 时钟 |
| ST7789 屏幕 | `SDA` | `GPIO 11` | `TFT_MOSI`（硬件 SPI 数据） | 硬件 SPI 单向数据输出 |
| ST7789 屏幕 | `RES` | `GPIO 14` | `TFT_RST`（硬件复位） | 低电平复位 |
| ST7789 屏幕 | `DC` | `GPIO 13` | `TFT_DC`（数据/命令选择） | 必须在 `tft.init()` 前调用 `SPI.begin(12, -1, 11, -1)` 避免被占为 MISO |
| ST7789 屏幕 | `CS` | `GPIO 10` | `TFT_CS`（片选） | 低电平选中 |
| ST7789 屏幕 | `BLK` | `GPIO 9` | `TFT_BLK`（背光控制） | 开机拉高点亮 |
| PCM5102A DAC | `VIN` | `3V3` | 电源正 | 接开发板 `3V3`（供电稳定且实测可用） |
| PCM5102A DAC | `GND` | `GND` | 电源地 | 禁止接 GPIO，必须与主控共地 |
| PCM5102A DAC | `SCK` | `GND` | 系统时钟选择 | 必须接地以启用芯片内部 PLL，悬空会导致无声或杂音 |
| PCM5102A DAC | `BCK` | `GPIO 4` | `I2S_BCLK`（I2S 位时钟） | 1.4112 MHz（44.1 kHz × 32） |
| PCM5102A DAC | `LRCK` | `GPIO 5` | `I2S_LRC`（左右声道时钟） | 44.1 kHz 帧时钟（注意紫色板上 `LRCK` 与 `DIN` 顺序） |
| PCM5102A DAC | `DIN` | `GPIO 6` | `I2S_DOUT`（I2S 音频数据） | 位于紫色板 `BCK` 与 `LRCK` 之间，切勿与 `LRCK` 接反 |
| 板载控制 | `BOOT` 键 | `GPIO 0` | `BOOT_BTN_PIN` | 内部上拉，低电平有效（短按/双击/长按） |

### 硬件连接规则与必查项

1. **排针必须焊锡固定**：PCM5102A 与 ST7789 均工作在 MHz 级高频总线，仅插针不焊接会导致虚接、断电或严重杂音。
2. **PCM5102A 背面焊盘配置**：紫色 GY-PCM5102 小板出厂时背面 `H1L` 到 `H4L` 默认可能全部断开，通电前必须按表短接（将板子背面文字摆正，上排 `H2L H1L`，下排 `H4L H3L`，每组只连相邻 2 格，切勿把左中右 3 格连成一坨）：

| 背面焊盘 | 对应功能脚 | 短接方式 | 作用说明 |
| --- | --- | --- | --- |
| `H1L`（右上） | `FLT` | **中 + 右 `L`** | 标准延时滤波模式 |
| `H2L`（左上） | `DEMP` | **中 + 右 `L`** | 关闭去加重 |
| `H3L`（右下） | `XSMT` | **左 `H` + 中** | **解除软静音（不连 `H` 会彻底无声）** |
| `H4L`（左下） | `FMT` | **中 + 右 `L`** | **标准 Philips I2S 格式（必选）** |

3. **引脚避让规则**：如需修改 `src/config.h` 里的 GPIO，请避开片上 Flash/PSRAM（`GPIO 26`–`37`）、原生 USB（`GPIO 19`、`20`）、串口日志（`GPIO 43`、`44`）以及启动引导脚（`GPIO 0`、`3`、`45`、`46`）。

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
