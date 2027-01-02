#ifndef UI_THEME_H
#define UI_THEME_H

#include <stdint.h>
#include "lvgl.h"
#include "ui_state.h"

/* Core Dark HiFi DAP Palette */
#define UI_COLOR_BG          0x0D0E12
#define UI_COLOR_SURFACE     0x14161D
#define UI_COLOR_CARD        0x1B1E26
#define UI_COLOR_CARD_ALT    0x232733
#define UI_COLOR_BORDER      0x2A2F3D
#define UI_COLOR_TEXT_MAIN   0xFFFFFF
#define UI_COLOR_TEXT_SUB    0x8E929B
#define UI_COLOR_TEXT_MUTED  0x5A5F6D
#define UI_COLOR_HEART       0xF43F5E
#define UI_COLOR_SUCCESS     0x10B981

#define UI_PAD_HOR           16
#define UI_PAD_VER           12

uint32_t ui_theme_accent_hex(ui_theme_id_t theme);
lv_color_t ui_theme_accent(ui_theme_id_t theme);
const char *ui_theme_name(ui_theme_id_t theme);
const char *ui_play_mode_short(ui_play_mode_t mode);
const char *ui_play_mode_name(ui_play_mode_t mode);
const char *ui_eq_name(ui_eq_preset_t eq);
void ui_eq_bands(ui_eq_preset_t eq, int8_t out_bands[5]);

#endif /* UI_THEME_H */
