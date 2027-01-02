# Espune

基于 `ESP32-S3` + `PCM5102A` + `ST7789` + `HW-125 TF 卡` + `EC11 旋钮` 的便携无损 HiFi 音乐播放器，支持 7 种主流音频格式、全屏海报与动态主题色、多编码同步 LRC 歌词、80 MHz 双缓冲 SPI DMA 丝滑动画与 4 档实时 DSP 音效。

![Espune 实物运行封面](docs/assets/cover.jpg)

## 功能特性

- **7 种主流音频格式实时解码（均支持进度跳转）**：直接读取 FAT32 格式 TF 卡，支持 `FLAC`（16/24-bit，`dr_flac` + 32 KB 内部 SRAM 滑动预读缓存）、`MP3`（Helix MP3）、`WAV`（16/24-bit）、`OGG`（`stb_vorbis`）、`AAC`（ADTS，Helix AAC）、`M4A`（MP4 解复用 + Helix AAC）与 `AIFF`（16/24-bit）。
- **4 档实时无缝 DSP 音效**：支持 `原声`、`醇厚低音`（120 Hz 分频独立超低音 + 280 Hz 浑浊挖槽 + 中高频提亮）、`Livehouse`（Freeverb 立体声近场混响）与 `空间 3D`（Termune 4 段均衡 + 24 ms 哈斯声场 + 压缩器），5 ms 边沿交叉淡变实时切换无爆音。
- **80 MHz 原生双缓冲 DMA 丝滑 UI**：`240 × 320` ST7789 屏幕采用原生 ESP-IDF `SPI2_HOST` 80 MHz Ping-Pong GDMA + PSRAM 脏区域增量推送，搭配阻尼弹簧果冻动效、站酷快乐体 4-bit 抗锯齿中文字体（带 U8g2 简繁中日韩回退）、LEDC 5 kHz PWM 亮度调节与 30 秒无操作自动降亮省电。
- **全屏专辑海报 & 多编码同步歌词**：自动加载歌曲同目录或内嵌封面（`cover.jpg` / 同名 `.jpg`），双线性放大为全屏海报并动态提取封面主题色，可无级调节海报暗色遮罩浓度；无封面时自动呈现「晴空柔光气泡」背景；5 行同步 `.lrc` 歌词自动识别 `UTF-8`、`UTF-16LE/BE` 与 `GBK` 编码。
- **双核解耦与断电记忆**：Core 1 独占音频解码、DSP 与 `8 × 512`（约 93 ms）I2S DMA 输出；Core 0 负责 200 Hz EC11 编码器任务、目录浏览（按项细粒度加锁，切目录不卡 FLAC）与 UI 渲染；通过 NVS 自动记忆上次播放曲目、进度、音量、循环模式、音效、屏幕亮度与遮罩浓度。

## 硬件规格与品牌说明

| 组件 | 芯片品牌 / 参考型号 | 核心规格与电气要求 |
| --- | --- | --- |
| 主控开发板 | 乐鑫 **Espressif ESP32-S3-DevKitC-1**（N16R8 规格） | 芯片 `ESP32-S3 (QFN56, rev v0.2)`，双核 240 MHz；**16 MB** Quad SPI Flash（3.3V）；**8 MB** OPI 片内 PSRAM（AP_3v3）；40 MHz 晶振；原生 USB-Serial/JTAG 与板载 **WCH CH343** USB 转串口 |
| 显示屏幕 | 矽创 **Sitronix ST7789** 驱动芯片（SPI TFT 裸屏模块） | 分辨率 `240 × 320`，RGB565 16-bit 彩色 IPS，8 针 4 线 SPI 接口；**3.3V** 供电与逻辑电平（禁止接 5V）；原生 `SPI2_HOST` `SPI_MODE3` 80 MHz 双缓冲 GDMA；`BLK` 支持 LEDC 5 kHz PWM 调光 |
| 音频 DAC | 德州仪器 **Texas Instruments PCM5102A**（紫色 **GY-PCM5102** 小板） | 32-bit I2S 立体声 DAC，内置电荷泵与板载 3.3V LDO，带 3.5 mm TRS 耳机/线路输出口；工作在 `44.1 kHz / 16-bit` 标准 Philips I2S；支持 3 线模式（`SCK` 接地启用内部 PLL） |
| TF 卡模块 | **HW-125** MicroSD 卡读写模块 | 板载 `3.3V` 稳压 LDO 与 **74HC125** 电平转换缓冲芯片；**VCC 必须接稳定 5V 供电**（经板载 LDO 降压至 3.3V，接 3.3V 会导致欠压无法识别）；使用独立 **HSPI** 总线（`20 MHz → 10 MHz → 4 MHz → 1 MHz` 阶梯挂载）；TF 卡文件系统需为 **FAT32** |
| 旋转编码器 | **EC11** 增量式正交旋转编码器模块（转接板丝印 **V635A**） | 20 定位格/圈，带下压微动开关，板载 `10 kΩ` 上拉电阻与硬件滤波电容；**3.3V** 供电以匹配 ESP32-S3 GPIO 电平；低电平有效（Active LOW）；使用 ESP32-S3 硬件 **PCNT** 正交解码 |
| 独立 5V 供电（可选） | 如 **HW-373** 等 5V 稳压/升压模块 | 若开发板 `5V` 引脚供电不足（实测电压偏低）导致 TF 卡挂载失败，可为 HW-125 提供独立 5V 供电，**负极必须与 ESP32-S3 `GND` 共地** |

## 完整引脚连接总表

全部引脚宏定义集中在 [src/config.h](src/config.h)，完整电气原理图、电源拓扑、分模块排针与 PCM5102A 背面焊盘图纸见 [硬件原理与接线图纸 (docs/HARDWARE_SCHEMATIC.md)](docs/HARDWARE_SCHEMATIC.md)。以下为已实机验证的完整接线对应表。

| 所属模块 | 模块引脚 | ESP32-S3 引脚 | 信号类型 / 宏定义 | 接线规则与注意事项 |
| --- | --- | --- | --- | --- |
| ST7789 屏幕 | `VCC` | `3V3` | 电源正 | 必须接 3.3V，切勿接 5V |
| ST7789 屏幕 | `GND` | `GND` | 电源地 | 与主控共地 |
| ST7789 屏幕 | `SCL` | `GPIO 12` | `TFT_SCLK`（`SPI2_HOST` 时钟） | 80 MHz 硬件 SPI 时钟 |
| ST7789 屏幕 | `SDA` | `GPIO 11` | `TFT_MOSI`（`SPI2_HOST` 数据） | 硬件 SPI 单向数据输出 |
| ST7789 屏幕 | `RES` | `GPIO 14` | `TFT_RST`（硬件复位） | 低电平复位 |
| ST7789 屏幕 | `DC` | `GPIO 13` | `TFT_DC`（数据/命令选择） | 独立控制线，勿与 MISO 冲突 |
| ST7789 屏幕 | `CS` | `GPIO 10` | `TFT_CS`（片选） | 低电平选中 |
| ST7789 屏幕 | `BLK` | `GPIO 9` | `TFT_BLK`（PWM 背光） | LEDC 5 kHz PWM 调光（支持 10%–100% 亮度与息屏降亮） |
| PCM5102A DAC | `VIN` | `3V3` | 电源正 | 接开发板 `3V3` |
| PCM5102A DAC | `GND` | `GND` | 电源地 | 禁止接 GPIO，必须与主控共地 |
| PCM5102A DAC | `SCK` | `GND` | 系统时钟选择 | 必须接地以启用芯片内部 PLL，悬空会导致无声或杂音 |
| PCM5102A DAC | `BCK` | `GPIO 4` | `I2S_BCLK`（I2S 位时钟） | 1.4112 MHz（44.1 kHz × 32） |
| PCM5102A DAC | `LRCK` | `GPIO 5` | `I2S_LRC`（左右声道时钟） | 44.1 kHz 帧时钟（注意紫色板上 `LRCK` 与 `DIN` 顺序） |
| PCM5102A DAC | `DIN` | `GPIO 6` | `I2S_DOUT`（I2S 音频数据） | 位于紫色板 `BCK` 与 `LRCK` 之间，切勿与 `LRCK` 接反 |
| HW-125 TF 卡 | `VCC` | `5V`（或独立 5V） | 电源正 | **必须接稳定 5V**（板载 LDO 需 ≥ 4.5V 输入才能输出稳定 3.3V） |
| HW-125 TF 卡 | `GND` | `GND` | 电源地 | 若使用外部独立 5V 供电，必须与 ESP32-S3 **共地** |
| HW-125 TF 卡 | `CS` | `GPIO 16` | `SD_CS_PIN`（`HSPI` 片选） | 独立 `HSPI` 总线，禁止与 ST7789 共用 SPI |
| HW-125 TF 卡 | `SCK` | `GPIO 17` | `SD_SCK_PIN`（`HSPI` 时钟） | 默认最高 20 MHz，失败自动阶梯降频 |
| HW-125 TF 卡 | `MOSI` | `GPIO 18` | `SD_MOSI_PIN`（`HSPI` 数据输入） | `sdSPI.begin(17, 8, 18, 16)` |
| HW-125 TF 卡 | `MISO` | `GPIO 8` | `SD_MISO_PIN`（`HSPI` 数据输出） | HW-125 的 `74HC125` 不会释放 MISO，必须独享此总线 |
| EC11 编码器 (V635A) | 第 1 脚 `5V` | `3V3` | 上拉电源正 | **实际接 3.3V**，匹配 ESP32-S3 3.3V GPIO 电平 |
| EC11 编码器 (V635A) | 第 2 脚 `GND` | `GND` | 公共地 | 与主控共地 |
| EC11 编码器 (V635A) | 第 3 脚 `KEY` | `GPIO 39` | `EC11_KEY_PIN`（下压开关） | 低电平有效，12 ms 消抖，500 ms 长按 |
| EC11 编码器 (V635A) | 第 4 脚 `S2` | `GPIO 41` | `EC11_S2_PIN`（B 相 / DT） | 硬件 PCNT 正交解码 B 相 |
| EC11 编码器 (V635A) | 第 5 脚 `S1` | `GPIO 40` | `EC11_S1_PIN`（A 相 / CLK） | 硬件 PCNT 正交解码 A 相（支持 `ENCODER_INVERT_DIR` 反转） |
| 板载控制 | `BOOT` 键 | `GPIO 0` | `BOOT_BTN_PIN` | 内部上拉，低电平有效（辅助短按/双击/长按） |

### 硬件连接规则与必查项

1. **排针必须焊锡固定**：ST7789（80 MHz）、HW-125（20 MHz）与 PCM5102A 均工作在 MHz 级高频总线，仅插针不焊接会导致花屏、读卡失败或严重杂音。
2. **TF 卡总线隔离与 5V 供电**：HW-125 必须使用独立 `HSPI`（不可与 ST7789 共用 SPI，避免 `74HC125` 占用 `MISO` 导致冲突）；若实测卡槽 3.3V 稳压输出偏低或一直提示 `NO TF CARD`，请检查 `VCC` 是否达到稳定 5V 且与主控共地。
3. **PCM5102A 背面焊盘配置**：紫色 GY-PCM5102 小板出厂时背面 `H1L` 到 `H4L` 默认可能全部断开，通电前必须按表短接（将板子背面文字摆正，上排 `H2L H1L`，下排 `H4L H3L`，每组只连相邻 2 格，切勿把左中右 3 格连成一坨）：

| 背面焊盘 | 对应功能脚 | 短接方式 | 作用说明 |
| --- | --- | --- | --- |
| `H1L`（右上） | `FLT` | **中 + 右 `L`** | 标准延时滤波模式 |
| `H2L`（左上） | `DEMP` | **中 + 右 `L`** | 关闭去加重 |
| `H3L`（右下） | `XSMT` | **左 `H` + 中** | **解除软静音（不连 `H` 会彻底无声）** |
| `H4L`（左下） | `FMT` | **中 + 右 `L`** | **标准 Philips I2S 格式（必选）** |

4. **引脚避让规则**：如需修改 [src/config.h](src/config.h) 里的 GPIO，请避开片上 Flash/OPI PSRAM（`GPIO 26`–`37`）、原生 USB（`GPIO 19`、`20`）、串口日志（`GPIO 43`、`44`）以及启动引导脚（`GPIO 0`、`3`、`45`、`46`）。

## 快速开始

1. 将 TF 卡格式化为 **FAT32**，按文件夹拷入歌曲（支持 `.flac` / `.mp3` / `.wav` / `.ogg` / `.aac` / `.m4a` / `.aiff`）。
   - **歌词**：在同目录放入与歌曲同名的 `.lrc` 文件（自动兼容 UTF-8 / UTF-16 / GBK）。
   - **封面**：在同目录放入与歌曲同名的 `.jpg` / `.jpeg` 或目录通用 `cover.jpg` / `folder.jpg`（也支持解析内嵌 JPG 封面）。
2. 编译并烧录固件（分区表 [partitions_16mb.csv](partitions_16mb.csv) 提供 4 MB `app0` 应用空间，开启 `-O3` 与 8 MB OPI PSRAM）：

```bash
pio run -e esp32-s3-devkitc-1 -t upload
```

3. 如需查看启动日志、TF 卡挂载频率或使用串口控制，打开 115200 波特率监视器：

```bash
pio device monitor -b 115200
```

## EC11 旋钮、按键与串口控制

### EC11 旋转编码器（主力操作）

| 当前界面 | 顺/逆时针旋转 | 短按 | 按住 + 旋转（Push & Turn） | 长按（500 ms，按住每 600 ms 连退） |
| --- | --- | --- | --- | --- |
| **首页 (Home)** | 上下循环切换菜单 | 进入对应功能 / 切换循环模式 | — | 若已在播歌，直接跳回播放页 |
| **音乐库 (Browser)** | 上下循环浏览文件夹与歌曲 | 进入文件夹 / 播放选中歌曲 | — | 返回上一级目录，根目录退回首页 |
| **播放页 (Player)** | 音量增减（步进 5%） | 播放 / 暂停（同步保存进度） | **快进 / 快退**（每格 ±5 秒，实时预览进度条与歌词） | 返回当前歌曲所在文件夹并定位到该曲 |
| **音效空间 (Effects)** | 实时试听切换 4 档 DSP | 应用并保存当前音效 | — | 返回首页 |
| **系统信息 & 设置** | 上下循环切换设置项 | 切换预设档位 / 重新扫描 TF 卡 | **精细调节**「屏幕亮度」或「海报遮罩浓度」（步进 ±5%） | 返回首页 |

### 辅助控制

- **板载 `BOOT` 键（`GPIO 0`）**：短按确认 / 播放暂停，双击切下一首，长按（800 ms）循环切换 DSP 音效。
- **串口控制（`115200` 波特率，单字符即时生效）**：
  - `p` 或空格：播放 / 暂停
  - `n` / `b`：下一首 / 上一首（列表页为下移/上移）
  - `f` / `j`：快进 / 快退 5 秒
  - `r`：重头播放当前歌曲
  - `e` / `E`：正/反向切换 DSP 音效
  - `m`：切换循环模式（列表循环 / 单曲循环 / 随机播放）
  - `d`：循环切换海报遮罩浓度
  - `+` / `-`：音量增减 5%
  - `s`：重新挂载 TF 卡并回到首页
  - `h`：打印指令帮助与当前状态

## 目录结构

```text
├── partitions_16mb.csv       # 16 MB Flash 分区表（4 MB app0 + NVS + 扩展分区）
├── platformio.ini            # PlatformIO 构建配置（esp32-s3-devkitc-1 与 PC SDL2 simulator）
├── docs/
│   ├── HARDWARE_SCHEMATIC.md # 硬件原理图、电源拓扑、分模块排针/焊盘图纸与网络表
│   └── assets/               # 封面图与矢量实物接线图/PCM5102 背面焊盘图
├── scripts/
│   └── generate_schematics.py# 矢量实物接线图与 PCM5102 背面焊盘图生成脚本
├── include/
│   ├── lv_conf.h             # PC 模拟器 LVGL 配置
│   └── third_party/          # dr_flac.h、stb_vorbis.c 等单头文件解码器
├── lib/
│   └── helix_aac/            # Helix AAC 解码库（用于 AAC / M4A）
└── src/
    ├── config.h              # 全部外设 GPIO 引脚、屏幕、音频、编码器与 TF 卡参数
    ├── player_state.h        # Core 1 与 Core 0 共享的快照、播放模式与命令队列类型
    ├── sd_library.h/.cpp     # 独立 HSPI TF 卡挂载、FAT32 目录浏览与细粒度线程锁
    ├── audio_source.h        # 音频源抽象接口
    ├── audio_mp3.h/.cpp      # 7 格式全能解码器（FLAC/MP3/WAV/OGG/AAC/M4A/AIFF）与 Seek
    ├── space3d_dsp.h/.cpp    # 4 档实时 DSP 引擎（原声/分频醇厚低音/Livehouse/空间3D）
    ├── audio_engine.h/.cpp   # Core 1 FreeRTOS 音频任务与 8×512 I2S DMA 驱动
    ├── ec11_encoder.h/.cpp   # EC11 硬件 PCNT 正交解码 + 200 Hz 按键/长按/按住旋转状态机
    ├── st7789_dma.h          # 原生 ESP-IDF SPI2_HOST 80 MHz Ping-Pong GDMA 与 PWM 背光
    ├── psram_canvas.h        # PSRAM 帧缓冲画布与脏区域对比推送
    ├── spring_anim.h         # 阻尼弹簧物理动效
    ├── cover_art.h/.cpp      # JPG 专辑封面加载、缩放与动态主题色提取
    ├── lrc_parser.h/.cpp     # 多编码（UTF-8 / UTF-16 / GBK）LRC 同步歌词解析器
    ├── gbk_table.h           # GBK -> Unicode 映射表
    ├── font_zcool_kuaile_16.h# 站酷快乐体 16px 4-bit 抗锯齿字库（6876 常用汉字）
    ├── player_ui.h/.cpp      # Core 0 五大界面渲染（首页/音乐库/播放页/音效/系统设置）
    ├── main.cpp              # 系统初始化、NVS 持久化、交互状态机与串口控制
    ├── sim/ & ui/            # PC 端 SDL2 + LVGL 桌面模拟器（独立环境）
```
