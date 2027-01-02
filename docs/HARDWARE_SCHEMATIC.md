# Espune 硬件原理与接线图纸

本文档根据当前工程代码与实机验证方案整理，涵盖系统框图、电源拓扑、整机电气连线图、分模块排针与焊盘图纸、完整网络表、GPIO 避让规则与通电前检查清单。全部引脚与总线参数均与 [src/config.h](../src/config.h)、[src/st7789_dma.h](../src/st7789_dma.h)、[src/audio_engine.cpp](../src/audio_engine.cpp)、[src/sd_library.cpp](../src/sd_library.cpp) 和 [src/ec11_encoder.cpp](../src/ec11_encoder.cpp) 保持一致。

## 1. 系统总体架构与总线拓扑

```mermaid
flowchart LR
  subgraph PWR["电源域"]
    USB5V["USB 5V / 外部独立 5V (HW-373)"]
    LDO3V3["ESP32-S3 板载 3.3V 稳压输出"]
    GND["公共地 GND"]
  end

  subgraph MCU["ESP32-S3-DevKitC-1 (N16R8)"]
    C0["Core 0: UI / 编码器 / 串口"]
    C1["Core 1: 音频解码 / DSP / I2S"]
    SPI2["SPI2_HOST (FSPI) 80 MHz GDMA"]
    HSPI["HSPI 20/10/4/1 MHz"]
    I2S0["I2S_NUM_0 16-bit 44.1 kHz (8x512 DMA)"]
    PCNT["硬件 PCNT x4 正交解码"]
    LEDC["LEDC PWM 5 kHz 8-bit"]
  end

  TFT["ST7789 240x320 IPS 屏幕 (3.3V)"]
  DAC["GY-PCM5102 (PCM5102A) DAC (3.3V)"]
  SD["HW-125 MicroSD 卡模块 (5V 输入)"]
  EC11["EC11 V635A 旋转编码器 (3.3V)"]
  BOOT["板载 BOOT 按键 (GPIO 0)"]

  USB5V -->|"5V"| MCU
  USB5V -->|"5V (需 >=4.5V)"| SD
  MCU --> LDO3V3
  LDO3V3 -->|"3.3V"| TFT
  LDO3V3 -->|"3.3V"| DAC
  LDO3V3 -->|"3.3V"| EC11

  SPI2 -->|"GPIO 12/11/10 + 13/14"| TFT
  LEDC -->|"GPIO 9 (BLK)"| TFT
  I2S0 -->|"GPIO 4/5/6 (BCK/LRCK/DIN)"| DAC
  HSPI <-->|"GPIO 17/18/8/16 (SCK/MOSI/MISO/CS)"| SD
  EC11 -->|"GPIO 40/41/39 (S1/S2/KEY)"| PCNT
  BOOT -->|"GPIO 0"| C0
```

## 2. 电源分配拓扑图

```text
+-------------------------------+
|  USB-C 5V 或 独立 5V (HW-373) |
+---------------+---------------+
                |
        +-------+---------------------------------------+
        |                                               |
        v (5V)                                          v (5V, 需 >= 4.5V)
+-------+------------------+                  +---------+------------------+
| ESP32-S3-DevKitC-1       |                  | HW-125 MicroSD 卡模块      |
| (板载 5V -> 3.3V LDO)    |                  | (板载 5V -> 3.3V LDO +     |
+-------+------------------+                  |  74HC125 电平转换芯片)     |
        |                                     +---------+------------------+
        | 3V3 输出                                      |
        +-------------------+-------------------+       |
        |                   |                   |       |
        v (3.3V 严禁接 5V)  v (3.3V)            v (3.3V 丝印标 5V 但实接 3.3V)
+-------+----------+ +------+-----------+ +-----+-------+----------+
| ST7789 屏幕模块  | | GY-PCM5102 DAC   | | EC11 编码器 (V635A)    |
| VCC = 3.3V       | | VIN = 3.3V       | | Pin1 (5V) = 3.3V       |
|                  | | SCK = GND (PLL)  | | 板载 10k 上拉至 3.3V   |
+-------+----------+ +------+-----------+ +-----+------------------+
        |                   |                   |       |
        +-------------------+-------------------+-------+
                            |
                            v
              +-------------+-------------+
              |     公共地线 (GND)         |
              |  所有模块与外部电源必须共地  |
              +---------------------------+
```

电源硬性约束：

1. ST7789 屏幕的 `VCC` 与逻辑引脚仅支持 `3.3V`，接入 `5V` 会烧毁屏幕。
2. EC11 (V635A) 转接板第 1 脚虽丝印标为 `5V`，实际必须接 `3V3`，使 `S1`、`S2`、`KEY` 的上拉高电平匹配 ESP32-S3 的 `3.3V` GPIO 容限。
3. HW-125 模块的 `VCC` 必须接稳定 `5V`（经板载 LDO 降压为 `3.3V` 给 TF 卡供电）。接入 `3.3V` 会导致 LDO 压差不足，卡槽欠压并报 `NO TF CARD`。
4. 若使用外部独立 `5V` 模块（如 HW-373）给 HW-125 供电，外部电源负极必须与 ESP32-S3 `GND` 可靠共地。

## 3. 整机电气连接原理图

图中标注以开发板引脚丝印和模块引脚丝印为准，连接线均代表直接电气导通。

```text
+-----------------------+                                 +-----------------------+
|  ST7789 240x320 TFT   |                                 |  GY-PCM5102 (I2S DAC) |
|  (SPI2_HOST 80 MHz)   |                                 |  (I2S_NUM_0 44.1 kHz) |
|                       |                                 |                       |
|  VCC  <---------------+---- 3V3                 3V3 ----+---------------> VIN   |
|  GND  <---------------+---- GND                 GND ----+---------------> GND   |
|                       |                         GND ----+---------------> SCK   |
|  SCL  <---------------+---- GPIO 12 (SCLK)  GPIO 4  ----+---------------> BCK   |
|  SDA  <---------------+---- GPIO 11 (MOSI)  GPIO 6  ----+---------------> DIN   |
|  RES  <---------------+---- GPIO 14 (RST)   GPIO 5  ----+---------------> LRCK  |
|  DC   <---------------+---- GPIO 13 (DC)                |                       |
|  CS   <---------------+---- GPIO 10 (CS)                |  [3.5 mm TRS 音频输出] |
|  BLK  <---------------+---- GPIO 9  (PWM)               +-----------------------+
+-----------------------+               |
                                        |
                    +-------------------+-------------------+
                    |        ESP32-S3-DevKitC-1 (N16R8)     |
                    |  16 MB QSPI Flash  |  8 MB OPI PSRAM  |
                    |  板载 BOOT 键: GPIO 0 (内部上拉低有效)  |
                    +-------------------+-------------------+
                                        |
+-----------------------+               |                 +-----------------------+
|  HW-125 MicroSD 模块  |               |                 |  EC11 编码器 (V635A)  |
|  (独立 HSPI 总线)     |               |                 |  (硬件 PCNT 正交解码) |
|                       |               |                 |                       |
|  VCC  <---------------+---- 5V (独立/板载)      3V3 ----+-----> Pin1 (丝印 5V)  |
|  GND  <---------------+---- GND                 GND ----+-----> Pin2 (GND)      |
|  CS   <---------------+---- GPIO 16 (CS)    GPIO 39 <---+-----  Pin3 (KEY)      |
|  SCK  <---------------+---- GPIO 17 (SCK)   GPIO 41 <---+-----  Pin4 (S2 / B相) |
|  MOSI <---------------+---- GPIO 18 (MOSI)  GPIO 40 <---+-----  Pin5 (S1 / A相) |
|  MISO ----------------+---> GPIO 8  (MISO)              |                       |
+-----------------------+                                 +-----------------------+
```

## 4. 分模块排针与关键焊盘图纸

### 4.1 ST7789 240×320 SPI 屏幕模块（8-pin）

```text
+-------------------------------------------------------+
|  [GND]  [VCC]  [SCL]  [SDA]  [RES]  [DC]  [CS]  [BLK] |
+----+------+------+------+------+------+-----+-----+---+
     |      |      |      |      |      |     |     |
    GND    3V3   IO12   IO11   IO14   IO13  IO10   IO9
```

驱动参数（见 [src/st7789_dma.h](../src/st7789_dma.h) 与 [src/config.h](../src/config.h)）：

- 硬件主机：`SPI2_HOST`（FSPI），`SPI_DMA_CH_AUTO`。
- 时钟与模式：`80 MHz`，`SPI_MODE3`，单向发送（`miso_io_num = -1`）。
- 缓冲机制：内部 SRAM 双 32 行 Ping-Pong DMA 缓冲（`15 KB × 2`），配合 PSRAM 全帧脏区域推送。
- 背光调光：`GPIO 9` 使用 LEDC 5 kHz、8-bit PWM 输出，支持 10% 至 100% 调光及 30 秒无操作自动降亮。

### 4.2 GY-PCM5102 (PCM5102A) 紫色 DAC 模块

#### 正面 6-pin 排针（注意 DIN 位于 BCK 与 LRCK 之间）

```text
+---------------------------------------------------+
|  [SCK]   [BCK]   [DIN]   [LRCK]   [GND]   [VIN]   |
+----+-------+-------+-------+--------+-------+-----+
     |       |       |       |        |       |
    GND     IO4     IO6     IO5      GND     3V3
   (启用     BCLK    DOUT    LRC     共地   电源正
   内部PLL)
```

I2S 参数（见 [src/audio_engine.cpp](../src/audio_engine.cpp)）：

- 外设通道：`I2S_NUM_0`，主模式（`I2S_ROLE_MASTER`），标准 Philips 16-bit 立体声格式。
- DMA 配置：`8 × 512` 帧缓冲（44.1 kHz 下约 93 ms）。
- 采样率适配：默认 `44100 Hz`（`BCK = 1.4112 MHz`），切歌时按音频源自动重配时钟（支持 `8000 Hz` 至 `192000 Hz`）。

#### 背面 H1L–H4L 跳线焊盘图（通电前必焊）

将紫色板背面翻起，丝印文字摆正。每组焊盘由左 `H`、中、右 `L` 共 3 个方格组成，每组只能短接相邻 2 格，严禁 3 格连锡。

```text
        左(H)  中  右(L)             左(H)  中  右(L)
  H2L   [ ]   [###===###]      H1L   [ ]   [###===###]
        (DEMP: 中+右 L)              (FLT: 中+右 L)

        左(H)  中  右(L)             左(H)  中  右(L)
  H4L   [ ]   [###===###]      H3L   [###===###]   [ ]
        (FMT: 中+右 L)               (XSMT: 左 H+中)
```

| 焊盘编号 | 位置 | 对应芯片引脚 | 短接方式 | 电气作用 |
| --- | --- | --- | --- | --- |
| `H1L` | 右上 | `FLT` | 中 + 右 `L` | 常规延时滤波模式 |
| `H2L` | 左上 | `DEMP` | 中 + 右 `L` | 关闭去加重 |
| `H3L` | 右下 | `XSMT` | 左 `H` + 中 | 解除软静音（断开会彻底无声） |
| `H4L` | 左下 | `FMT` | 中 + 右 `L` | 标准 Philips I2S 格式 |

### 4.3 HW-125 MicroSD 卡读写模块（6-pin）

```text
+-----------------------------------------------+
|  [GND]   [VCC]   [MISO]  [MOSI]  [SCK]  [CS]  |
+----+-------+-------+-------+-------+------+---+
     |       |       |       |       |      |
    GND     5V      IO8    IO18    IO17   IO16
   (共地)  (必须5V)
```

总线与挂载说明（见 [src/sd_library.cpp](../src/sd_library.cpp)）：

- 硬件主机：独立 `HSPI`，禁止与 ST7789 共用 SPI，因为 HW-125 板载 `74HC125` 不会释放 `MISO` 线。
- 阶梯降频挂载：依次尝试 `20 MHz -> 10 MHz -> 4 MHz -> 1 MHz`。全部失败时自动以 `400 kHz` 发送原始 `CMD0` 打印 `R1` 诊断码。
- 文件系统要求：FAT32。

### 4.4 EC11 旋转编码器模块（V635A，5-pin）

```text
+-------------------------------------------+
|  Pin1    Pin2    Pin3    Pin4    Pin5     |
|  [5V]    [GND]   [KEY]   [S2]    [S1]     |
+----+-------+-------+-------+-------+------+
     |       |       |       |       |
    3V3     GND    IO39    IO41    IO40
  (实接3.3V)       开关    B相/DT  A相/CLK
```

解码与按键参数（见 [src/ec11_encoder.cpp](../src/ec11_encoder.cpp) 与 [src/config.h](../src/config.h)）：

- 输入模式：`S1`、`S2`、`KEY` 均启用 `INPUT_PULLUP`，叠加 V635A 板载 `10 kΩ` 上拉电阻与滤波电容，低电平有效。
- 旋转解码：ESP32-S3 硬件 `PCNT` x4 正交解码，`10 us` 硬件毛刺滤波器，`4` 脉冲每定位格，默认方向反转（`ENCODER_INVERT_DIR = true`）。
- 采样与消抖：Core 0 独立 200 Hz 任务轮询（5 ms 周期），按键消抖 `12 ms`，长按阈值 `500 ms`。

## 5. 完整网络表（Netlist）与 GPIO 避让表

### 5.1 完整信号与电源网络表

| 网络名 | 源端引脚 | 目标端引脚 | 电平 / 方向 | 固件宏定义（[src/config.h](../src/config.h)） |
| --- | --- | --- | --- | --- |
| `PWR_5V` | USB 5V / 外部 5V | DevKitC `5V`, HW-125 `VCC` | 5.0V 电源 | 无 |
| `PWR_3V3` | DevKitC `3V3` | ST7789 `VCC`, PCM5102A `VIN`, EC11 `Pin1(5V)` | 3.3V 电源 | 无 |
| `GND` | DevKitC `GND` | ST7789 `GND`, PCM5102A `GND` & `SCK`, HW-125 `GND`, EC11 `GND`, 外部电源负极 | 0V 参考地 | 无 |
| `TFT_SCLK` | `GPIO 12` | ST7789 `SCL` | 3.3V OUT | `TFT_SCLK` |
| `TFT_MOSI` | `GPIO 11` | ST7789 `SDA` | 3.3V OUT | `TFT_MOSI` |
| `TFT_RST` | `GPIO 14` | ST7789 `RES` | 3.3V OUT | `TFT_RST` |
| `TFT_DC` | `GPIO 13` | ST7789 `DC` | 3.3V OUT | `TFT_DC` |
| `TFT_CS` | `GPIO 10` | ST7789 `CS` | 3.3V OUT | `TFT_CS` |
| `TFT_BLK` | `GPIO 9` | ST7789 `BLK` | 3.3V PWM OUT | `TFT_BLK` |
| `I2S_BCLK` | `GPIO 4` | PCM5102A `BCK` | 3.3V OUT | `I2S_BCLK` |
| `I2S_LRC` | `GPIO 5` | PCM5102A `LRCK` | 3.3V OUT | `I2S_LRC` |
| `I2S_DOUT` | `GPIO 6` | PCM5102A `DIN` | 3.3V OUT | `I2S_DOUT` |
| `SD_CS` | `GPIO 16` | HW-125 `CS` | 3.3V OUT | `SD_CS_PIN` |
| `SD_SCK` | `GPIO 17` | HW-125 `SCK` | 3.3V OUT | `SD_SCK_PIN` |
| `SD_MOSI` | `GPIO 18` | HW-125 `MOSI` | 3.3V OUT | `SD_MOSI_PIN` |
| `SD_MISO` | `GPIO 8` | HW-125 `MISO` | 3.3V IN | `SD_MISO_PIN` |
| `EC11_KEY` | `GPIO 39` | EC11 `Pin3(KEY)` | 3.3V IN | `EC11_KEY_PIN` |
| `EC11_S1` | `GPIO 40` | EC11 `Pin5(S1)` | 3.3V IN | `EC11_S1_PIN` |
| `EC11_S2` | `GPIO 41` | EC11 `Pin4(S2)` | 3.3V IN | `EC11_S2_PIN` |
| `BOOT_BTN` | `GPIO 0` | 板载 `BOOT` 键 | 3.3V IN | `BOOT_BTN_PIN` |

### 5.2 保留与避让 GPIO 清单

修改 [src/config.h](../src/config.h) 调整引脚时，必须避开下表引脚。

| GPIO 范围 | 占用用途 | 违规后果 |
| --- | --- | --- |
| `GPIO 26`–`GPIO 37` | 片上 16 MB Quad Flash 与 8 MB OPI PSRAM | 系统崩溃、无法启动或 PSRAM 读写异常 |
| `GPIO 19`, `GPIO 20` | 原生 USB-Serial/JTAG（`D-` / `D+`） | 丢失原生 USB 烧录与串口日志 |
| `GPIO 43`, `GPIO 44` | UART0（`TXD0` / `RXD0`，连 CH343） | 串口日志乱码或无法下载 |
| `GPIO 0`, `3`, `45`, `46` | Strapping 启动引导脚 | 上电误入下载模式或芯片电压配置错误（`GPIO 0` 仅作板载 BOOT 键） |

## 6. 双核软硬件数据流图

```mermaid
flowchart TD
  subgraph CORE1["Core 1: 实时音频管线 (Priority 4)"]
    TF["TF 卡 (HSPI)"] --> DEC["7 格式解码器 (FLAC/MP3/WAV/OGG/AAC/M4A/AIFF)"]
    DEC --> DSP["4 档 DSP (原声/醇厚低音/Livehouse/空间3D)"]
    DSP --> I2SDMA["I2S_NUM_0 DMA (8 x 512 帧)"]
    I2SDMA --> PCM["PCM5102A -> 3.5 mm 输出"]
  end

  subgraph CORE0["Core 0: 交互与渲染管线"]
    EC["EC11 PCNT + 200 Hz 任务"] --> FSM["主状态机 & NVS 持久化"]
    BTN["BOOT 键 / 串口控制"] --> FSM
    FSM --> UI["PlayerUI (封面 / LRC 歌词 / 弹簧动效)"]
    UI --> FB["PSRAM 帧缓冲 + 脏区域计算"]
    FB --> GDMA["SPI2_HOST 80 MHz Ping-Pong GDMA (15 KB x 2)"]
    GDMA --> LCD["ST7789 240x320 显示"]
  end

  FSM <-->|"FreeRTOS 命令队列 & 播放快照"| CORE1
  TF -->|"细粒度互斥锁读取目录/封面/LRC"| UI
```

## 7. 物料清单（BOM）与通电前检查清单

### 7.1 物料清单

| 序号 | 名称 | 推荐规格 / 型号 | 数量 | 关键说明 |
| --- | --- | --- | --- | --- |
| 1 | 主控开发板 | Espressif ESP32-S3-DevKitC-1 (N16R8) | 1 | 16 MB Flash + 8 MB OPI PSRAM |
| 2 | 显示屏 | ST7789 240×320 8-pin SPI IPS 屏 | 1 | 3.3V 供电，支持 BLK PWM |
| 3 | 音频 DAC | GY-PCM5102 (TI PCM5102A 紫色小板) | 1 | 需手工短接背面 `H1L`–`H4L` |
| 4 | TF 卡模块 | HW-125 MicroSD 读写模块 | 1 | 5V 供电，板载 3.3V LDO + 74HC125 |
| 5 | 旋转编码器 | EC11 编码器模块（V635A 转接板） | 1 | 20 定位格/圈，带按键，实接 3.3V |
| 6 | MicroSD 卡 | FAT32 格式 TF 卡 | 1 | 建议 Class 10 及以上 |
| 7 | 独立 5V 模块（可选） | HW-373 或同类 5V 稳压模块 | 0–1 | 仅在开发板 5V 压降导致读卡失败时使用 |
| 8 | 焊接辅材 | 排针、杜邦线或硅胶线、焊锡 | 若干 | 所有高频总线排针必须焊锡固定 |

### 7.2 通电前检查清单

1. **排针焊接检查**：确认 ST7789、HW-125 与 PCM5102A 的排针均已焊锡固定，无虚焊与连锡。
2. **电源短路检查**：用万用表蜂鸣档测量 `5V` 对 `GND`、`3V3` 对 `GND`、`5V` 对 `3V3`，均不应短路。
3. **电压核对**：确认 ST7789 `VCC` 和 EC11 `Pin1(5V)` 接在 `3V3`，HW-125 `VCC` 接在 `5V`。
4. **共地检查**：确认开发板与 4 个外设（及可选外部 5V 电源负极）的 `GND` 之间导通电阻接近 `0 Ω`。
5. **PCM5102A 专项检查**：确认 `SCK` 已接 `GND`、`DIN` 接 `GPIO 6`、`LRCK` 接 `GPIO 5`，且背面 `H1L`/`H2L`/`H4L` 均短接中+右 `L`，`H3L` 短接左 `H`+中。
