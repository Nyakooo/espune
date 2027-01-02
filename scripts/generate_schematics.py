#!/usr/bin/env python3
"""Generate realistic hardware prototype SVG diagrams for Espune.

Outputs:
  - docs/assets/espune_wiring_prototype.svg
  - docs/assets/pcm5102_back_jumpers.svg
"""

from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / "docs" / "assets"

FONT_SANS = "'Noto Sans CJK SC', 'WenQuanYi Micro Hei', 'PingFang SC', 'Microsoft YaHei', sans-serif"
FONT_MONO = "'JetBrains Mono', 'DejaVu Sans Mono', 'Consolas', monospace"


def esc(text: str) -> str:
    return escape(str(text))


def build_wiring_svg() -> str:
    W, H = 1600, 1080
    out = []
    add = out.append

    add(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">')
    add("""<defs>
  <linearGradient id="bgGrad" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#f8fafc"/>
    <stop offset="100%" stop-color="#eef2f6"/>
  </linearGradient>
  <linearGradient id="pcbBlack" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#272c35"/>
    <stop offset="100%" stop-color="#14171c"/>
  </linearGradient>
  <linearGradient id="pcbPurple" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#6b21a8"/>
    <stop offset="100%" stop-color="#4c1d95"/>
  </linearGradient>
  <linearGradient id="pcbBlue" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#1d4ed8"/>
    <stop offset="100%" stop-color="#1e3a8a"/>
  </linearGradient>
  <linearGradient id="pcbTft" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#1e293b"/>
    <stop offset="100%" stop-color="#0f172a"/>
  </linearGradient>
  <linearGradient id="pcbGreen" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#166534"/>
    <stop offset="100%" stop-color="#14532d"/>
  </linearGradient>
  <linearGradient id="metalSilver" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#e2e8f0"/>
    <stop offset="50%" stop-color="#cbd5e1"/>
    <stop offset="100%" stop-color="#94a3b8"/>
  </linearGradient>
  <linearGradient id="tftScreen" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#0ea5e9"/>
    <stop offset="55%" stop-color="#1e3a8a"/>
    <stop offset="100%" stop-color="#0f172a"/>
  </linearGradient>
  <filter id="cardShadow" x="-8%" y="-8%" width="118%" height="118%">
    <feDropShadow dx="0" dy="6" stdDeviation="7" flood-color="#0f172a" flood-opacity="0.18"/>
  </filter>
  <filter id="wireShadow" x="-5%" y="-5%" width="112%" height="112%">
    <feDropShadow dx="0" dy="1.5" stdDeviation="1.2" flood-color="#0f172a" flood-opacity="0.22"/>
  </filter>
  <pattern id="grid" width="24" height="24" patternUnits="userSpaceOnUse">
    <path d="M 24 0 L 0 0 0 24" fill="none" stroke="#cbd5e1" stroke-width="0.6" stroke-opacity="0.45"/>
  </pattern>
</defs>""")

    # Background + engineering grid
    add(f'<rect width="{W}" height="{H}" fill="url(#bgGrad)"/>')
    add(f'<rect width="{W}" height="{H}" fill="url(#grid)"/>')

    # Header bar
    add(f'<rect x="28" y="18" width="{W - 56}" height="64" rx="12" fill="#0f172a" filter="url(#cardShadow)"/>')
    add(f'<text x="52" y="48" fill="#f8fafc" font-family="{FONT_SANS}" font-size="22" font-weight="700">Espune 整机实物原型接线图 (ESP32-S3-DevKitC-1 N16R8)</text>')
    add(f'<text x="52" y="70" fill="#94a3b8" font-family="{FONT_SANS}" font-size="13">对齐 src/config.h 实机引脚 | 左排 J1 与右排 J3 按官方 DevKitC-1 v1.1 物理顺序排布（接线以板载丝印为准）</text>')
    add(f'<rect x="{W - 255}" y="32" width="205" height="36" rx="8" fill="#1e293b" stroke="#334155"/>')
    add(f'<text x="{W - 152}" y="55" text-anchor="middle" fill="#38bdf8" font-family="{FONT_MONO}" font-size="13" font-weight="700">44.1kHz I2S · 80MHz SPI</text>')

    # ------------------------------------------------------------------
    # CENTER: ESP32-S3-DevKitC-1 (N16R8) Realistic Board
    # ------------------------------------------------------------------
    esp_x, esp_y, esp_w, esp_h = 680, 112, 250, 770
    add('<g id="esp32-board" filter="url(#cardShadow)">')
    add(f'<rect x="{esp_x}" y="{esp_y}" width="{esp_w}" height="{esp_h}" rx="14" fill="url(#pcbBlack)" stroke="#475569" stroke-width="2"/>')

    # PCB antenna area at top
    add(f'<rect x="{esp_x + 58}" y="{esp_y + 10}" width="134" height="36" rx="4" fill="#1e293b" stroke="#334155"/>')
    # Meander gold trace
    add(f'<path d="M {esp_x+72} {esp_y+38} V {esp_y+20} H {esp_x+88} V {esp_y+38} H {esp_x+104} V {esp_y+20} H {esp_x+120} V {esp_y+38} H {esp_x+136} V {esp_y+20} H {esp_x+152} V {esp_y+38} H {esp_x+168} V {esp_y+20} H {esp_x+178}" fill="none" stroke="#eab308" stroke-width="2.6" stroke-linecap="round"/>')

    # Silver WROOM-1 RF shield
    add(f'<rect x="{esp_x + 52}" y="{esp_y + 52}" width="146" height="148" rx="6" fill="url(#metalSilver)" stroke="#64748b" stroke-width="1.5"/>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 104}" text-anchor="middle" fill="#1e293b" font-family="{FONT_MONO}" font-size="13" font-weight="700">ESP32-S3</text>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 124}" text-anchor="middle" fill="#334155" font-family="{FONT_MONO}" font-size="12" font-weight="700">WROOM-1</text>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 146}" text-anchor="middle" fill="#0f172a" font-family="{FONT_MONO}" font-size="11" font-weight="700">N16R8</text>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 168}" text-anchor="middle" fill="#475569" font-family="{FONT_SANS}" font-size="10">16MB Flash · 8MB PSRAM</text>')

    # Board silkscreen center details
    add(f'<text x="{esp_x + 125}" y="{esp_y + 232}" text-anchor="middle" fill="#94a3b8" font-family="{FONT_MONO}" font-size="11" font-weight="700">ESP32-S3-DevKitC-1</text>')
    # RGB LED & PWR LED
    add(f'<rect x="{esp_x + 109}" y="{esp_y + 515}" width="32" height="32" rx="4" fill="#e2e8f0" stroke="#64748b"/>')
    add(f'<circle cx="{esp_x + 125}" cy="{esp_y + 531}" r="9" fill="#38bdf8" opacity="0.85"/>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 562}" text-anchor="middle" fill="#94a3b8" font-family="{FONT_MONO}" font-size="9">RGB (IO48)</text>')

    # Red PWR LED
    add(f'<circle cx="{esp_x + 125}" cy="{esp_y + 602}" r="5" fill="#ef4444"/>')
    add(f'<text x="{esp_x + 125}" y="{esp_y + 619}" text-anchor="middle" fill="#fca5a5" font-family="{FONT_MONO}" font-size="9">PWR</text>')

    # RST & BOOT buttons
    for bx, label, sub in [(esp_x + 62, "RST", "EN"), (esp_x + 148, "BOOT", "GPIO 0")]:
        add(f'<rect x="{bx}" y="{esp_y + 648}" width="40" height="34" rx="4" fill="#cbd5e1" stroke="#64748b"/>')
        add(f'<circle cx="{bx + 20}" cy="{esp_y + 665}" r="8" fill="#1e293b"/>')
        add(f'<text x="{bx + 20}" y="{esp_y + 696}" text-anchor="middle" fill="#e2e8f0" font-family="{FONT_MONO}" font-size="10" font-weight="700">{label}</text>')
        add(f'<text x="{bx + 20}" y="{esp_y + 709}" text-anchor="middle" fill="#94a3b8" font-family="{FONT_MONO}" font-size="9">{sub}</text>')

    # Dual USB-C metallic ports at bottom
    for ux, ulabel in [(esp_x + 56, "USB (JTAG)"), (esp_x + 142, "UART (CH343)")]:
        add(f'<rect x="{ux}" y="{esp_y + esp_h - 24}" width="52" height="30" rx="5" fill="url(#metalSilver)" stroke="#475569" stroke-width="1.5"/>')
        add(f'<text x="{ux + 26}" y="{esp_y + esp_h - 30}" text-anchor="middle" fill="#cbd5e1" font-family="{FONT_MONO}" font-size="8.5">{ulabel}</text>')

    # Pinout arrays (official ESP32-S3-DevKitC-1 v1.1 2x22)
    j1_pins = [
        ("3V3", "3V3", "#f97316"),
        ("3V3_2", "3V3", "#f97316"),
        ("RST", "RST", "#64748b"),
        ("IO4", "4", "#9333ea"),
        ("IO5", "5", "#9333ea"),
        ("IO6", "6", "#9333ea"),
        ("IO7", "7", "#475569"),
        ("IO15", "15", "#475569"),
        ("IO16", "16", "#0d9488"),
        ("IO17", "17", "#0d9488"),
        ("IO18", "18", "#0d9488"),
        ("IO8", "8", "#0d9488"),
        ("IO3", "3*", "#64748b"),
        ("IO46", "46*", "#64748b"),
        ("IO9", "9", "#d97706"),
        ("IO10", "10", "#2563eb"),
        ("IO11", "11", "#2563eb"),
        ("IO12", "12", "#2563eb"),
        ("IO13", "13", "#2563eb"),
        ("IO14", "14", "#2563eb"),
        ("5V", "5V", "#dc2626"),
        ("GND_L", "GND", "#334155"),
    ]
    j3_pins = [
        ("GND_R1", "GND", "#334155"),
        ("IO43", "43*", "#64748b"),
        ("IO44", "44*", "#64748b"),
        ("IO1", "1", "#475569"),
        ("IO2", "2", "#475569"),
        ("IO42", "42", "#475569"),
        ("IO41", "41", "#16a34a"),
        ("IO40", "40", "#16a34a"),
        ("IO39", "39", "#16a34a"),
        ("IO38", "38", "#475569"),
        ("IO37", "37*", "#64748b"),
        ("IO36", "36*", "#64748b"),
        ("IO35", "35*", "#64748b"),
        ("IO0", "0", "#64748b"),
        ("IO45", "45*", "#64748b"),
        ("IO48", "48", "#475569"),
        ("IO47", "47", "#475569"),
        ("IO21", "21", "#475569"),
        ("IO20", "20*", "#64748b"),
        ("IO19", "19*", "#64748b"),
        ("GND_R2", "GND", "#334155"),
        ("GND_R3", "GND", "#334155"),
    ]

    used_esp_keys = {
        "3V3", "3V3_2", "IO4", "IO5", "IO6", "IO16", "IO17", "IO18", "IO8",
        "IO9", "IO10", "IO11", "IO12", "IO13", "IO14", "5V", "GND_L",
        "GND_R1", "IO41", "IO40", "IO39",
    }

    pin_start_y = esp_y + 104
    pin_step = 28.5
    esp_pin_pos = {}

    # Header labels J1 / J3
    add(f'<text x="{esp_x + 18}" y="{esp_y + 84}" fill="#94a3b8" font-family="{FONT_MONO}" font-size="11" font-weight="700">J1</text>')
    add(f'<text x="{esp_x + esp_w - 32}" y="{esp_y + 84}" fill="#94a3b8" font-family="{FONT_MONO}" font-size="11" font-weight="700">J3</text>')

    for idx, (key, label, col) in enumerate(j1_pins):
        py = pin_start_y + idx * pin_step
        px = esp_x + 18
        esp_pin_pos[key] = (px - 8, py)
        active = key in used_esp_keys
        ring = col if active else "#475569"
        fill = "#facc15" if active else "#64748b"
        add(f'<circle cx="{px}" cy="{py}" r="7" fill="{ring}" stroke="#0f172a" stroke-width="1.2"/>')
        add(f'<circle cx="{px}" cy="{py}" r="3.2" fill="{fill}"/>')
        txt_col = "#f8fafc" if active else "#64748b"
        add(f'<text x="{px + 13}" y="{py + 4}" fill="{txt_col}" font-family="{FONT_MONO}" font-size="11" font-weight="{"700" if active else "400"}">{esc(label)}</text>')

    for idx, (key, label, col) in enumerate(j3_pins):
        py = pin_start_y + idx * pin_step
        px = esp_x + esp_w - 18
        esp_pin_pos[key] = (px + 8, py)
        active = key in used_esp_keys
        ring = col if active else "#475569"
        fill = "#facc15" if active else "#64748b"
        add(f'<circle cx="{px}" cy="{py}" r="7" fill="{ring}" stroke="#0f172a" stroke-width="1.2"/>')
        add(f'<circle cx="{px}" cy="{py}" r="3.2" fill="{fill}"/>')
        txt_col = "#f8fafc" if active else "#64748b"
        add(f'<text x="{px - 13}" y="{py + 4}" text-anchor="end" fill="{txt_col}" font-family="{FONT_MONO}" font-size="11" font-weight="{"700" if active else "400"}">{esc(label)}</text>')

    add('</g>')  # end esp32-board

    # ------------------------------------------------------------------
    # TOP-LEFT: GY-PCM5102 (PCM5102A) Purple DAC Module
    # ------------------------------------------------------------------
    dac_x, dac_y, dac_w, dac_h = 62, 112, 340, 212
    add('<g id="pcm5102-module" filter="url(#cardShadow)">')
    add(f'<rect x="{dac_x}" y="{dac_y}" width="{dac_w}" height="{dac_h}" rx="12" fill="url(#pcbPurple)" stroke="#a855f7" stroke-width="2"/>')
    # Mounting holes
    for mx, my in [(dac_x + 18, dac_y + 18), (dac_x + 18, dac_y + dac_h - 18)]:
        add(f'<circle cx="{mx}" cy="{my}" r="6.5" fill="#e2e8f0" stroke="#facc15" stroke-width="2"/>')
    # 3.5mm TRS stereo audio jack on left side
    add(f'<rect x="{dac_x - 24}" y="{dac_y + 66}" width="32" height="58" rx="4" fill="#1e293b" stroke="#64748b" stroke-width="1.5"/>')
    add(f'<rect x="{dac_x - 32}" y="{dac_y + 77}" width="10" height="36" rx="2" fill="#94a3b8"/>')
    add(f'<text x="{dac_x + 14}" y="{dac_y + 142}" fill="#e9d5ff" font-family="{FONT_SANS}" font-size="10.5">3.5mm 立体声输出</text>')
    # PCM5102A IC
    add(f'<rect x="{dac_x + 112}" y="{dac_y + 68}" width="72" height="56" rx="4" fill="#0f172a" stroke="#94a3b8" stroke-width="1"/>')
    add(f'<text x="{dac_x + 148}" y="{dac_y + 94}" text-anchor="middle" fill="#e2e8f0" font-family="{FONT_MONO}" font-size="10" font-weight="700">PCM5102A</text>')
    add(f'<text x="{dac_x + 148}" y="{dac_y + 110}" text-anchor="middle" fill="#94a3b8" font-family="{FONT_MONO}" font-size="9">TI 32-bit</text>')
    # Title
    add(f'<text x="{dac_x + 36}" y="{dac_y + 28}" fill="#ffffff" font-family="{FONT_SANS}" font-size="15" font-weight="700">GY-PCM5102 紫色 DAC 小板</text>')
    add(f'<text x="{dac_x + 36}" y="{dac_y + 47}" fill="#ddd6fe" font-family="{FONT_SANS}" font-size="11">3.3V 供电 · SCK 必须接地启用内部 PLL</text>')
    add(f'<rect x="{dac_x + 16}" y="{dac_y + 162}" width="204" height="36" rx="6" fill="#3b0764" stroke="#c084fc" stroke-width="1"/>')
    add(f'<text x="{dac_x + 24}" y="{dac_y + 178}" fill="#fde047" font-family="{FONT_SANS}" font-size="10.2" font-weight="700">注意：DIN 夹在 BCK 与 LRCK 之间</text>')
    add(f'<text x="{dac_x + 24}" y="{dac_y + 193}" fill="#e9d5ff" font-family="{FONT_SANS}" font-size="9.8">背面 H1L-H4L 跳线焊盘须按附图短接</text>')

    # 6-pin header on right edge of DAC (real physical order: VIN, GND, LRCK, DIN, BCK, SCK or top-to-bottom)
    # Putting VIN, GND, SCK, BCK, DIN, LRCK in exact physical sequence: VIN, GND, LRCK, DIN, BCK, SCK!
    dac_pins = [
        ("VIN", "VIN (3.3V)", "#f97316"),
        ("GND", "GND", "#334155"),
        ("LRCK", "LRCK", "#9333ea"),
        ("DIN", "DIN", "#a855f7"),
        ("BCK", "BCK", "#7e22ce"),
        ("SCK", "SCK (接GND)", "#334155"),
    ]
    dac_pin_pos = {}
    for idx, (pkey, plabel, col) in enumerate(dac_pins):
        py = dac_y + 38 + idx * 28
        px = dac_x + dac_w - 18
        dac_pin_pos[pkey] = (px + 8, py)
        add(f'<circle cx="{px}" cy="{py}" r="6.5" fill="{col}" stroke="#ffffff" stroke-width="1.3"/>')
        add(f'<circle cx="{px}" cy="{py}" r="2.8" fill="#facc15"/>')
        add(f'<text x="{px - 13}" y="{py + 4}" text-anchor="end" fill="#ffffff" font-family="{FONT_MONO}" font-size="11" font-weight="700">{esc(plabel)}</text>')
    add('</g>')

    # ------------------------------------------------------------------
    # MID-LEFT: HW-125 MicroSD Card Module (Blue PCB)
    # ------------------------------------------------------------------
    sd_x, sd_y, sd_w, sd_h = 62, 356, 340, 214
    add('<g id="hw125-module" filter="url(#cardShadow)">')
    add(f'<rect x="{sd_x}" y="{sd_y}" width="{sd_w}" height="{sd_h}" rx="12" fill="url(#pcbBlue)" stroke="#60a5fa" stroke-width="2"/>')
    # Metal MicroSD card cage
    add(f'<rect x="{sd_x + 14}" y="{sd_y + 60}" width="112" height="114" rx="5" fill="url(#metalSilver)" stroke="#475569" stroke-width="1.5"/>')
    add(f'<text x="{sd_x + 70}" y="{sd_y + 114}" text-anchor="middle" fill="#1e293b" font-family="{FONT_MONO}" font-size="12" font-weight="700">MicroSD</text>')
    add(f'<text x="{sd_x + 70}" y="{sd_y + 132}" text-anchor="middle" fill="#334155" font-family="{FONT_MONO}" font-size="10">FAT32</text>')
    # 74HC125 IC & AMS1117 LDO
    add(f'<rect x="{sd_x + 142}" y="{sd_y + 66}" width="64" height="44" rx="3" fill="#0f172a" stroke="#94a3b8"/>')
    add(f'<text x="{sd_x + 174}" y="{sd_y + 92}" text-anchor="middle" fill="#e2e8f0" font-family="{FONT_MONO}" font-size="9.5">74HC125</text>')
    add(f'<rect x="{sd_x + 146}" y="{sd_y + 124}" width="56" height="32" rx="3" fill="#0f172a" stroke="#94a3b8"/>')
    add(f'<text x="{sd_x + 174}" y="{sd_y + 144}" text-anchor="middle" fill="#fca5a5" font-family="{FONT_MONO}" font-size="9">3.3V LDO</text>')

    add(f'<text x="{sd_x + 18}" y="{sd_y + 28}" fill="#ffffff" font-family="{FONT_SANS}" font-size="15" font-weight="700">HW-125 MicroSD 卡模块</text>')
    add(f'<text x="{sd_x + 18}" y="{sd_y + 47}" fill="#bfdbfe" font-family="{FONT_SANS}" font-size="11">独立 HSPI 总线 (20→1 MHz) · 必须接 5V</text>')
    add(f'<rect x="{sd_x + 14}" y="{sd_y + 180}" width="222" height="24" rx="5" fill="#172554" stroke="#60a5fa" stroke-width="1"/>')
    add(f'<text x="{sd_x + 24}" y="{sd_y + 196}" fill="#fde047" font-family="{FONT_SANS}" font-size="10.5" font-weight="700">禁止与 ST7789 共用 SPI (MISO 不释放)</text>')

    sd_pins = [
        ("CS", "CS", "#0d9488"),
        ("SCK", "SCK", "#0d9488"),
        ("MOSI", "MOSI", "#14b8a6"),
        ("MISO", "MISO", "#0f766e"),
        ("VCC", "VCC (5V)", "#dc2626"),
        ("GND", "GND", "#334155"),
    ]
    sd_pin_pos = {}
    for idx, (pkey, plabel, col) in enumerate(sd_pins):
        py = sd_y + 38 + idx * 28
        px = sd_x + sd_w - 18
        sd_pin_pos[pkey] = (px + 8, py)
        add(f'<circle cx="{px}" cy="{py}" r="6.5" fill="{col}" stroke="#ffffff" stroke-width="1.3"/>')
        add(f'<circle cx="{px}" cy="{py}" r="2.8" fill="#facc15"/>')
        add(f'<text x="{px - 13}" y="{py + 4}" text-anchor="end" fill="#ffffff" font-family="{FONT_MONO}" font-size="11" font-weight="700">{esc(plabel)}</text>')
    add('</g>')

    # ------------------------------------------------------------------
    # BOTTOM-LEFT: ST7789 240x320 IPS Display Module
    # ------------------------------------------------------------------
    tft_x, tft_y, tft_w, tft_h = 62, 602, 340, 286
    add('<g id="st7789-module" filter="url(#cardShadow)">')
    add(f'<rect x="{tft_x}" y="{tft_y}" width="{tft_w}" height="{tft_h}" rx="12" fill="url(#pcbTft)" stroke="#38bdf8" stroke-width="2"/>')
    # IPS Screen glass mockup
    sx, sy, sw, sh = tft_x + 22, tft_y + 52, 168, 212
    add(f'<rect x="{sx}" y="{sy}" width="{sw}" height="{sh}" rx="8" fill="#020617" stroke="#475569" stroke-width="2"/>')
    add(f'<rect x="{sx + 6}" y="{sy + 6}" width="{sw - 12}" height="{sh - 12}" rx="4" fill="url(#tftScreen)"/>')
    # Mini Espune UI inside screen
    add(f'<text x="{sx + 16}" y="{sy + 26}" fill="#e0f2fe" font-family="{FONT_MONO}" font-size="10" font-weight="700">PLAYING · FLAC</text>')
    add(f'<text x="{sx + 16}" y="{sy + 44}" fill="#ffffff" font-family="{FONT_SANS}" font-size="11" font-weight="700">Espune HiFi</text>')
    add(f'<rect x="{sx + 16}" y="{sy + 54}" width="134" height="2" fill="#38bdf8" opacity="0.6"/>')
    # Spectrum bars
    bar_heights = [38, 62, 50, 74, 58, 44, 66, 36]
    for bi, bh in enumerate(bar_heights):
        bx = sx + 18 + bi * 16.5
        add(f'<rect x="{bx:.1f}" y="{sy + 150 - bh}" width="11" height="{bh}" rx="2" fill="#7dd3fc" opacity="0.9"/>')
    # Progress bar
    add(f'<rect x="{sx + 16}" y="{sy + 168}" width="134" height="5" rx="2.5" fill="#1e293b"/>')
    add(f'<rect x="{sx + 16}" y="{sy + 168}" width="84" height="5" rx="2.5" fill="#38bdf8"/>')
    add(f'<text x="{sx + 16}" y="{sy + 190}" fill="#cbd5e1" font-family="{FONT_MONO}" font-size="9">01:42 / 03:20   VOL 65%</text>')

    add(f'<text x="{tft_x + 20}" y="{tft_y + 26}" fill="#ffffff" font-family="{FONT_SANS}" font-size="15" font-weight="700">ST7789 240×320 IPS 屏幕</text>')
    add(f'<text x="{tft_x + 20}" y="{tft_y + 43}" fill="#7dd3fc" font-family="{FONT_SANS}" font-size="11">SPI2_HOST 80 MHz GDMA · 仅支持 3.3V</text>')

    tft_pins = [
        ("BLK", "BLK (PWM)", "#d97706"),
        ("CS", "CS", "#2563eb"),
        ("SDA", "SDA (MOSI)", "#3b82f6"),
        ("SCL", "SCL (SCLK)", "#1d4ed8"),
        ("DC", "DC", "#60a5fa"),
        ("RES", "RES (RST)", "#2563eb"),
        ("VCC", "VCC (3.3V)", "#f97316"),
        ("GND", "GND", "#334155"),
    ]
    tft_pin_pos = {}
    for idx, (pkey, plabel, col) in enumerate(tft_pins):
        py = tft_y + 62 + idx * 29
        px = tft_x + tft_w - 18
        tft_pin_pos[pkey] = (px + 8, py)
        add(f'<circle cx="{px}" cy="{py}" r="6.5" fill="{col}" stroke="#ffffff" stroke-width="1.3"/>')
        add(f'<circle cx="{px}" cy="{py}" r="2.8" fill="#facc15"/>')
        add(f'<text x="{px - 13}" y="{py + 4}" text-anchor="end" fill="#ffffff" font-family="{FONT_MONO}" font-size="10.8" font-weight="700">{esc(plabel)}</text>')
    add('</g>')

    # ------------------------------------------------------------------
    # TOP-RIGHT: EC11 Rotary Encoder Module (V635A)
    # ------------------------------------------------------------------
    ec_x, ec_y, ec_w, ec_h = 1178, 178, 358, 250
    add('<g id="ec11-module" filter="url(#cardShadow)">')
    add(f'<rect x="{ec_x}" y="{ec_y}" width="{ec_w}" height="{ec_h}" rx="12" fill="url(#pcbGreen)" stroke="#4ade80" stroke-width="2"/>')
    add(f'<text x="{ec_x + 20}" y="{ec_y + 28}" fill="#ffffff" font-family="{FONT_SANS}" font-size="15" font-weight="700">EC11 旋转编码器 (V635A 转接板)</text>')
    add(f'<text x="{ec_x + 20}" y="{ec_y + 47}" fill="#bbf7d0" font-family="{FONT_SANS}" font-size="11">硬件 PCNT x4 正交解码 · 板载 10kΩ 上拉</text>')

    # Realistic metallic rotary encoder shaft & base
    cx, cy = ec_x + 260, ec_y + 132
    add(f'<rect x="{cx - 42}" y="{cy - 42}" width="84" height="84" rx="8" fill="#94a3b8" stroke="#475569" stroke-width="2"/>')
    add(f'<circle cx="{cx}" cy="{cy}" r="32" fill="#cbd5e1" stroke="#475569" stroke-width="2"/>')
    add(f'<circle cx="{cx}" cy="{cy}" r="22" fill="url(#metalSilver)" stroke="#334155" stroke-width="1.5"/>')
    # D-shaft flat cut
    add(f'<path d="M {cx - 14} {cy - 14} L {cx + 14} {cy - 14}" stroke="#334155" stroke-width="2.5"/>')
    add(f'<text x="{cx}" y="{cy + 60}" text-anchor="middle" fill="#dcfce7" font-family="{FONT_SANS}" font-size="10.5">20 定位格/圈 · 带下压键</text>')

    add(f'<rect x="{ec_x + 18}" y="{ec_y + 206}" width="322" height="30" rx="6" fill="#052e16" stroke="#4ade80" stroke-width="1"/>')
    add(f'<text x="{ec_x + 28}" y="{ec_y + 225}" fill="#fde047" font-family="{FONT_SANS}" font-size="10.5" font-weight="700">Pin1 丝印标 5V，实际必须接 3V3 以匹配 3.3V GPIO</text>')

    ec_pins = [
        ("GND", "Pin2 GND", "#334155"),
        ("5V", "Pin1 5V(接3V3)", "#f97316"),
        ("S2", "Pin4 S2 (B相)", "#16a34a"),
        ("S1", "Pin5 S1 (A相)", "#22c55e"),
        ("KEY", "Pin3 KEY (开关)", "#15803d"),
    ]
    ec_pin_pos = {}
    for idx, (pkey, plabel, col) in enumerate(ec_pins):
        py = ec_y + 72 + idx * 27
        px = ec_x + 18
        ec_pin_pos[pkey] = (px - 8, py)
        add(f'<circle cx="{px}" cy="{py}" r="6.5" fill="{col}" stroke="#ffffff" stroke-width="1.3"/>')
        add(f'<circle cx="{px}" cy="{py}" r="2.8" fill="#facc15"/>')
        add(f'<text x="{px + 13}" y="{py + 4}" fill="#ffffff" font-family="{FONT_MONO}" font-size="10.8" font-weight="700">{esc(plabel)}</text>')
    add('</g>')

    # ------------------------------------------------------------------
    # BOTTOM-RIGHT: Optional External 5V Power & Notes Box
    # ------------------------------------------------------------------
    pwr_x, pwr_y, pwr_w, pwr_h = 1178, 476, 358, 178
    add('<g id="ext-pwr-module">')
    add(f'<rect x="{pwr_x}" y="{pwr_y}" width="{pwr_w}" height="{pwr_h}" rx="12" fill="#fff7ed" stroke="#ea580c" stroke-width="2" stroke-dasharray="7 5"/>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 28}" fill="#9a3412" font-family="{FONT_SANS}" font-size="14.5" font-weight="700">可选：独立 5V 电源模块 (如 HW-373)</text>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 52}" fill="#7c2d12" font-family="{FONT_SANS}" font-size="11.5">触发条件：开发板 5V 引脚实测电压偏低，</text>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 70}" fill="#7c2d12" font-family="{FONT_SANS}" font-size="11.5">导致 HW-125 欠压报 NO TF CARD 时启用。</text>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 98}" fill="#b91c1c" font-family="{FONT_SANS}" font-size="11.5" font-weight="700">• 5V+ 仅接 HW-125 VCC（勿倒灌 3.3V 外设）</text>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 120}" fill="#1e293b" font-family="{FONT_SANS}" font-size="11.5" font-weight="700">• 负极 GND 必须与 ESP32-S3 GND 共地</text>')
    add(f'<text x="{pwr_x + 18}" y="{pwr_y + 148}" fill="#475569" font-family="{FONT_MONO}" font-size="10.5">USB-C 供电正常时直接从 J1-21 (5V) 取电即可</text>')
    add('</g>')

    # Pinout Warning & Avoid Box (Bottom-Right below Optional 5V)
    av_x, av_y, av_w, av_h = 1178, 682, 358, 206
    add('<g id="avoid-box" filter="url(#cardShadow)">')
    add(f'<rect x="{av_x}" y="{av_y}" width="{av_w}" height="{av_h}" rx="12" fill="#ffffff" stroke="#cbd5e1" stroke-width="1.5"/>')
    add(f'<rect x="{av_x}" y="{av_y}" width="{av_w}" height="34" rx="12" fill="#1e293b"/>')
    add(f'<rect x="{av_x}" y="{av_y + 20}" width="{av_w}" height="14" fill="#1e293b"/>')
    add(f'<text x="{av_x + 16}" y="{av_y + 22}" fill="#f8fafc" font-family="{FONT_SANS}" font-size="13" font-weight="700">关键硬件规则与避让引脚 (*)</text>')
    rules = [
        ("1. 高频排针必焊：", "80MHz 屏 / 20MHz 卡 / I2S 禁插针悬空"),
        ("2. 禁止占用引脚：", "IO26-37 (Flash/PSRAM), IO19/20 (USB)"),
        ("3. 串口/启动脚：", "IO43/44 (UART0), IO0/3/45/46 (Strap)"),
        ("4. 共地必检项：", "所有模块 GND 与 PCM5102 SCK 连地"),
        ("5. 3.3V 严格区：", "ST7789 与 EC11 严禁接 5V 电源"),
    ]
    for ri, (rhead, rbody) in enumerate(rules):
        ry = av_y + 58 + ri * 28
        add(f'<text x="{av_x + 16}" y="{ry}" fill="#0f172a" font-family="{FONT_SANS}" font-size="11.5" font-weight="700">{esc(rhead)}</text>')
        add(f'<text x="{av_x + 114}" y="{ry}" fill="#334155" font-family="{FONT_SANS}" font-size="11">{esc(rbody)}</text>')
    add('</g>')

    # ------------------------------------------------------------------
    # REALISTIC COLORED JUMPER WIRES (Orthogonal with rounded corners)
    # ------------------------------------------------------------------
    def draw_wire(pts, color, width=3.2, dashed=False):
        d_parts = [f"M {pts[0][0]:.1f} {pts[0][1]:.1f}"]
        for i in range(1, len(pts) - 1):
            p0, p1, p2 = pts[i - 1], pts[i], pts[i + 1]
            # Small 8px corner radius
            dx1, dy1 = p1[0] - p0[0], p1[1] - p0[1]
            dx2, dy2 = p2[0] - p1[0], p2[1] - p1[1]
            l1 = (dx1 * dx1 + dy1 * dy1) ** 0.5
            l2 = (dx2 * dx2 + dy2 * dy2) ** 0.5
            r = min(8.0, l1 / 2.2, l2 / 2.2)
            if r < 1:
                d_parts.append(f"L {p1[0]:.1f} {p1[1]:.1f}")
            else:
                ax = p1[0] - dx1 / l1 * r
                ay = p1[1] - dy1 / l1 * r
                bx = p1[0] + dx2 / l2 * r
                by = p1[1] + dy2 / l2 * r
                d_parts.append(f"L {ax:.1f} {ay:.1f} Q {p1[0]:.1f} {p1[1]:.1f} {bx:.1f} {by:.1f}")
        d_parts.append(f"L {pts[-1][0]:.1f} {pts[-1][1]:.1f}")
        d = " ".join(d_parts)
        dash_attr = ' stroke-dasharray="6 4"' if dashed else ""
        # White halo for crisp crossings
        add(f'<path d="{d}" fill="none" stroke="#ffffff" stroke-width="{width + 2.6}" stroke-linecap="round" stroke-linejoin="round" opacity="0.85"/>')
        add(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round"{dash_attr}/>')

    def route_h_channel(p_start, p_end, channel_x, color, width=3.2):
        draw_wire([p_start, (channel_x, p_start[1]), (channel_x, p_end[1]), p_end], color, width)

    add('<g id="wires" filter="url(#wireShadow)">')

    # --- Power Bus Lines ---
    # 3.3V bus from J1-Pin1 (3V3) to DAC VIN, TFT VCC, and around top to EC11 Pin1 (5V silkscreen -> 3V3)
    p_3v3_1 = esp_pin_pos["3V3"]
    p_3v3_2 = esp_pin_pos["3V3_2"]
    # 3V3 -> DAC VIN
    route_h_channel(dac_pin_pos["VIN"], p_3v3_1, 470, "#f97316", 3.4)
    # 3V3 -> TFT VCC (routed cleanly in vertical power lane x=446)
    route_h_channel(tft_pin_pos["VCC"], p_3v3_2, 446, "#f97316", 3.4)
    # 3V3 -> EC11 Pin1 (over the top of ESP32 cleanly at y=98)
    ec_3v3 = ec_pin_pos["5V"]
    draw_wire([p_3v3_1, (648, p_3v3_1[1]), (648, 98), (1088, 98), (1088, ec_3v3[1]), ec_3v3], "#f97316", 3.4)

    # GND bus on Left (vertical GND trunk at x=428 from DAC GND all the way down to TFT GND)
    p_gnd_l = esp_pin_pos["GND_L"]
    gnd_trunk_x = 428
    draw_wire([dac_pin_pos["GND"], (gnd_trunk_x, dac_pin_pos["GND"][1]), (gnd_trunk_x, tft_pin_pos["GND"][1]), tft_pin_pos["GND"]], "#334155", 3.4)
    draw_wire([dac_pin_pos["SCK"], (gnd_trunk_x, dac_pin_pos["SCK"][1])], "#334155", 3.2)
    draw_wire([sd_pin_pos["GND"], (gnd_trunk_x, sd_pin_pos["GND"][1])], "#334155", 3.2)
    draw_wire([(gnd_trunk_x, p_gnd_l[1]), p_gnd_l], "#334155", 3.4)
    # Junction dots on left GND trunk
    for jy in [dac_pin_pos["SCK"][1], sd_pin_pos["GND"][1], p_gnd_l[1]]:
        add(f'<circle cx="{gnd_trunk_x}" cy="{jy}" r="4.2" fill="#334155" stroke="#ffffff" stroke-width="1.2"/>')

    # 5V wire from ESP32 J1-21 (5V) to HW-125 VCC (lane x=464)
    route_h_channel(sd_pin_pos["VCC"], esp_pin_pos["5V"], 464, "#dc2626", 3.6)

    # --- I2S DAC Signal Wires (Purple) ---
    route_h_channel(dac_pin_pos["BCK"], esp_pin_pos["IO4"], 514, "#7e22ce")
    route_h_channel(dac_pin_pos["LRCK"], esp_pin_pos["IO5"], 534, "#9333ea")
    route_h_channel(dac_pin_pos["DIN"], esp_pin_pos["IO6"], 554, "#a855f7")

    # --- HW-125 HSPI Signal Wires (Teal) ---
    route_h_channel(sd_pin_pos["CS"], esp_pin_pos["IO16"], 574, "#0d9488")
    route_h_channel(sd_pin_pos["SCK"], esp_pin_pos["IO17"], 592, "#0f766e")
    route_h_channel(sd_pin_pos["MOSI"], esp_pin_pos["IO18"], 610, "#14b8a6")
    route_h_channel(sd_pin_pos["MISO"], esp_pin_pos["IO8"], 628, "#0284c7")

    # --- ST7789 SPI2 + PWM Signal Wires (Blue / Amber) ---
    route_h_channel(tft_pin_pos["BLK"], esp_pin_pos["IO9"], 502, "#d97706")
    route_h_channel(tft_pin_pos["CS"], esp_pin_pos["IO10"], 520, "#2563eb")
    route_h_channel(tft_pin_pos["SDA"], esp_pin_pos["IO11"], 538, "#3b82f6")
    route_h_channel(tft_pin_pos["SCL"], esp_pin_pos["IO12"], 556, "#1d4ed8")
    route_h_channel(tft_pin_pos["DC"], esp_pin_pos["IO13"], 574, "#60a5fa")
    route_h_channel(tft_pin_pos["RES"], esp_pin_pos["IO14"], 592, "#1e40af")

    # --- EC11 V635A Wires on Right (Green + GND) ---
    route_h_channel(esp_pin_pos["GND_R1"], ec_pin_pos["GND"], 1046, "#334155", 3.4)
    route_h_channel(esp_pin_pos["IO41"], ec_pin_pos["S2"], 1010, "#16a34a")
    route_h_channel(esp_pin_pos["IO40"], ec_pin_pos["S1"], 1030, "#22c55e")
    route_h_channel(esp_pin_pos["IO39"], ec_pin_pos["KEY"], 1050, "#15803d")

    add('</g>')  # end wires

    # ------------------------------------------------------------------
    # Wire Group Callout Badges (clean inline labels in routing lanes)
    # ------------------------------------------------------------------
    def badge(x, y, text, bg, fg="#ffffff"):
        bw = len(text) * 7.8 + 18
        add(f'<rect x="{x - bw/2:.1f}" y="{y - 11}" width="{bw:.1f}" height="22" rx="11" fill="{bg}" stroke="#ffffff" stroke-width="1.5"/>')
        add(f'<text x="{x:.1f}" y="{y + 4}" text-anchor="middle" fill="{fg}" font-family="{FONT_MONO}" font-size="10.5" font-weight="700">{esc(text)}</text>')

    badge(534, 240, "I2S_NUM_0 (IO4/5/6)", "#7e22ce")
    badge(600, 466, "HSPI (IO16/17/18/8)", "#0f766e")
    badge(546, 650, "SPI2 80MHz (IO9-14)", "#1d4ed8")
    badge(1030, 385, "PCNT (IO39/40/41)", "#15803d")

    # ------------------------------------------------------------------
    # FOOTER LEGEND BAR
    # ------------------------------------------------------------------
    leg_y = 928
    add(f'<rect x="28" y="{leg_y}" width="{W - 56}" height="126" rx="12" fill="#ffffff" stroke="#cbd5e1" stroke-width="1.5" filter="url(#cardShadow)"/>')
    add(f'<text x="52" y="{leg_y + 28}" fill="#0f172a" font-family="{FONT_SANS}" font-size="14" font-weight="700">线色与总线图例</text>')

    legend_items = [
        ("#dc2626", "5V 电源线 (仅接 HW-125 VCC)"),
        ("#f97316", "3.3V 电源线 (ST7789 / PCM5102A / EC11)"),
        ("#334155", "GND 公共地 (含 PCM5102A SCK 接地)"),
        ("#7e22ce", "I2S_NUM_0 音频总线 (GPIO 4/5/6)"),
        ("#0d9488", "独立 HSPI TF 卡总线 (GPIO 16/17/18/8)"),
        ("#2563eb", "SPI2_HOST 80MHz 屏幕总线 (GPIO 10-14)"),
        ("#d97706", "LEDC 5kHz PWM 背光 (GPIO 9)"),
        ("#16a34a", "EC11 硬件 PCNT 正交编码与按键 (GPIO 39-41)"),
    ]
    for i, (lcol, ltxt) in enumerate(legend_items):
        col_i = i % 4
        row_i = i // 4
        lx = 52 + col_i * 380
        ly = leg_y + 62 + row_i * 36
        add(f'<line x1="{lx}" y1="{ly - 4}" x2="{lx + 34}" y2="{ly - 4}" stroke="{lcol}" stroke-width="5" stroke-linecap="round"/>')
        add(f'<text x="{lx + 44}" y="{ly}" fill="#1e293b" font-family="{FONT_SANS}" font-size="12.5">{esc(ltxt)}</text>')

    add('</svg>')
    return "\n".join(out)


def build_pcm5102_back_svg() -> str:
    W, H = 980, 500
    out = []
    add = out.append

    add(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">')
    add("""<defs>
  <linearGradient id="bg2" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#f8fafc"/>
    <stop offset="100%" stop-color="#eef2f6"/>
  </linearGradient>
  <linearGradient id="purpleBack" x1="0" y1="0" x2="1" y2="1">
    <stop offset="0%" stop-color="#6b21a8"/>
    <stop offset="100%" stop-color="#3b0764"/>
  </linearGradient>
  <linearGradient id="solderBlob" x1="0" y1="0" x2="0" y2="1">
    <stop offset="0%" stop-color="#f8fafc"/>
    <stop offset="45%" stop-color="#cbd5e1"/>
    <stop offset="100%" stop-color="#64748b"/>
  </linearGradient>
  <filter id="sh2" x="-6%" y="-6%" width="114%" height="114%">
    <feDropShadow dx="0" dy="5" stdDeviation="6" flood-color="#0f172a" flood-opacity="0.18"/>
  </filter>
</defs>""")

    add(f'<rect width="{W}" height="{H}" fill="url(#bg2)"/>')
    add(f'<rect x="20" y="16" width="{W - 40}" height="56" rx="10" fill="#0f172a"/>')
    add(f'<text x="42" y="42" fill="#f8fafc" font-family="{FONT_SANS}" font-size="19" font-weight="700">GY-PCM5102 背面 H1L–H4L 跳线焊盘实景短接图</text>')
    add(f'<text x="42" y="61" fill="#94a3b8" font-family="{FONT_SANS}" font-size="12">将紫色小板背面翻起、丝印文字摆正；每组 3 个方格中仅短接相邻 2 格，严禁 3 格连锡</text>')

    # Left: Realistic Purple PCB Back View
    bx, by, bw, bh = 36, 94, 540, 374
    add('<g filter="url(#sh2)">')
    add(f'<rect x="{bx}" y="{by}" width="{bw}" height="{bh}" rx="16" fill="url(#purpleBack)" stroke="#a855f7" stroke-width="2.5"/>')
    # Mounting holes
    for mx, my in [(bx + 26, by + 26), (bx + bw - 26, by + 26), (bx + 26, by + bh - 26), (bx + bw - 26, by + bh - 26)]:
        add(f'<circle cx="{mx}" cy="{my}" r="10" fill="#f8fafc" stroke="#eab308" stroke-width="3"/>')

    add(f'<text x="{bx + bw/2}" y="{by + 36}" text-anchor="middle" fill="#e9d5ff" font-family="{FONT_MONO}" font-size="14" font-weight="700">GY-PCM5102 BACK VIEW (背面丝印摆正)</text>')

    # 4 Solder Jumper Groups: H2L (top-left), H1L (top-right), H4L (bot-left), H3L (bot-right)
    jumpers = [
        ("H2L", "DEMP · 关闭去加重", bx + 78, by + 98, "right"),
        ("H1L", "FLT · 常规滤波", bx + 318, by + 98, "right"),
        ("H4L", "FMT · Philips I2S", bx + 78, by + 234, "right"),
        ("H3L", "XSMT · 解除软静音", bx + 318, by + 234, "left"),
    ]

    for name, desc, jx, jy, side in jumpers:
        # Silkscreen box
        add(f'<rect x="{jx - 16}" y="{jy - 28}" width="182" height="106" rx="8" fill="#581c87" fill-opacity="0.55" stroke="#c084fc" stroke-width="1.2" stroke-dasharray="4 3"/>')
        add(f'<text x="{jx + 75}" y="{jy - 8}" text-anchor="middle" fill="#ffffff" font-family="{FONT_MONO}" font-size="16" font-weight="700">{name}</text>')
        # H / M / L labels
        add(f'<text x="{jx + 20}" y="{jy + 12}" text-anchor="middle" fill="#fde047" font-family="{FONT_MONO}" font-size="11" font-weight="700">H</text>')
        add(f'<text x="{jx + 75}" y="{jy + 12}" text-anchor="middle" fill="#e2e8f0" font-family="{FONT_MONO}" font-size="11">中</text>')
        add(f'<text x="{jx + 130}" y="{jy + 12}" text-anchor="middle" fill="#7dd3fc" font-family="{FONT_MONO}" font-size="11" font-weight="700">L</text>')

        # 3 gold copper pads
        for pi in range(3):
            px = jx + pi * 55
            add(f'<rect x="{px}" y="{jy + 20}" width="40" height="30" rx="4" fill="#eab308" stroke="#fef08a" stroke-width="1.5"/>')

        # Metallic solder blob bridging 2 adjacent pads
        if side == "right":
            # Bridge middle (jx+55) and right L (jx+110)
            add(f'<rect x="{jx + 58}" y="{jy + 22}" width="89" height="26" rx="13" fill="url(#solderBlob)" stroke="#ffffff" stroke-width="1.5"/>')
            add(f'<text x="{jx + 102}" y="{jy + 39}" text-anchor="middle" fill="#0f172a" font-family="{FONT_SANS}" font-size="10.5" font-weight="700">焊锡短接</text>')
        else:
            # Bridge left H (jx) and middle (jx+55)
            add(f'<rect x="{jx + 3}" y="{jy + 22}" width="89" height="26" rx="13" fill="url(#solderBlob)" stroke="#ffffff" stroke-width="1.5"/>')
            add(f'<text x="{jx + 47}" y="{jy + 39}" text-anchor="middle" fill="#0f172a" font-family="{FONT_SANS}" font-size="10.5" font-weight="700">焊锡短接</text>')

        add(f'<text x="{jx + 75}" y="{jy + 68}" text-anchor="middle" fill="#f3e8ff" font-family="{FONT_SANS}" font-size="11.5" font-weight="700">{esc(desc)}</text>')

    add('</g>')

    # Right: Verification & Forbidden Example Panel
    rx, ry, rw, rh = 602, 94, 358, 374
    add('<g filter="url(#sh2)">')
    add(f'<rect x="{rx}" y="{ry}" width="{rw}" height="{rh}" rx="14" fill="#ffffff" stroke="#cbd5e1" stroke-width="1.5"/>')
    add(f'<text x="{rx + 20}" y="{ry + 32}" fill="#0f172a" font-family="{FONT_SANS}" font-size="15" font-weight="700">焊接对照与常见错误</text>')

    # Summary rows
    rows = [
        ("H1L (右上)", "中 + 右 L", "标准延时滤波", "#0284c7"),
        ("H2L (左上)", "中 + 右 L", "关闭去加重", "#0284c7"),
        ("H3L (右下)", "左 H + 中", "解除软静音 (必焊)", "#dc2626"),
        ("H4L (左下)", "中 + 右 L", "标准 Philips I2S", "#0284c7"),
    ]
    for i, (r1, r2, r3, col) in enumerate(rows):
        yy = ry + 64 + i * 38
        add(f'<rect x="{rx + 18}" y="{yy - 18}" width="{rw - 36}" height="30" rx="6" fill="#f8fafc" stroke="#e2e8f0"/>')
        add(f'<text x="{rx + 28}" y="{yy + 1}" fill="#0f172a" font-family="{FONT_MONO}" font-size="12" font-weight="700">{r1}</text>')
        add(f'<text x="{rx + 132}" y="{yy + 1}" fill="{col}" font-family="{FONT_SANS}" font-size="12" font-weight="700">{r2}</text>')
        add(f'<text x="{rx + 216}" y="{yy + 1}" fill="#334155" font-family="{FONT_SANS}" font-size="11.5">{r3}</text>')

    # Wrong example box
    wy = ry + 228
    add(f'<rect x="{rx + 18}" y="{wy}" width="{rw - 36}" height="128" rx="10" fill="#fef2f2" stroke="#ef4444" stroke-width="1.8"/>')
    add(f'<text x="{rx + 32}" y="{wy + 26}" fill="#b91c1c" font-family="{FONT_SANS}" font-size="13.5" font-weight="700">错误示范：严禁把左中右 3 格连成一坨</text>')
    # Draw 3 pads bridged completely with red X
    px0 = rx + 66
    py0 = wy + 44
    for pi in range(3):
        add(f'<rect x="{px0 + pi * 55}" y="{py0}" width="40" height="28" rx="4" fill="#eab308" stroke="#fef08a"/>')
    add(f'<rect x="{px0 + 4}" y="{py0 + 2}" width="142" height="24" rx="12" fill="#94a3b8" stroke="#dc2626" stroke-width="2"/>')
    add(f'<line x1="{px0 - 10}" y1="{py0 - 4}" x2="{px0 + 160}" y2="{py0 + 32}" stroke="#dc2626" stroke-width="3.5"/>')
    add(f'<line x1="{px0 + 160}" y1="{py0 - 4}" x2="{px0 - 10}" y2="{py0 + 32}" stroke="#dc2626" stroke-width="3.5"/>')
    add(f'<text x="{rx + 32}" y="{wy + 98}" fill="#7f1d1d" font-family="{FONT_SANS}" font-size="11.5">左(H)为 3.3V，右(L)为 GND，三格连锡会</text>')
    add(f'<text x="{rx + 32}" y="{wy + 116}" fill="#7f1d1d" font-family="{FONT_SANS}" font-size="11.5" font-weight="700">直接造成 3.3V 对地短路，烧毁稳压芯片！</text>')

    add('</g>')
    add('</svg>')
    return "\n".join(out)


def main() -> None:
    ASSETS.mkdir(parents=True, exist_ok=True)
    wiring_path = ASSETS / "espune_wiring_prototype.svg"
    pcm_path = ASSETS / "pcm5102_back_jumpers.svg"
    wiring_path.write_text(build_wiring_svg(), encoding="utf-8")
    pcm_path.write_text(build_pcm5102_back_svg(), encoding="utf-8")
    print(f"Wrote {wiring_path.relative_to(ROOT)} ({wiring_path.stat().st_size} bytes)")
    print(f"Wrote {pcm_path.relative_to(ROOT)} ({pcm_path.stat().st_size} bytes)")


if __name__ == "__main__":
    main()
