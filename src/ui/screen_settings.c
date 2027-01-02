#include "ui_screens.h"
#include "ui_theme.h"

#include <stddef.h>

#define SETTINGS_ROW_COUNT 4

typedef struct {
    lv_obj_t *row;
    lv_obj_t *indicator;
    lv_obj_t *lbl_name;
    lv_obj_t *lbl_val;
} setting_row_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *lbl_ver;
    setting_row_t rows[SETTINGS_ROW_COUNT];
    lv_obj_t *lbl_hw_accent;
} settings_widgets_t;

static settings_widgets_t s_set;

static void create_setting_row(lv_obj_t *parent, setting_row_t *out, const char *name) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, lv_pct(100), 40);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_left(row, 0, 0);
    lv_obj_set_style_pad_right(row, 10, 0);
    lv_obj_set_style_pad_ver(row, 6, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    out->indicator = lv_obj_create(row);
    lv_obj_set_size(out->indicator, 3, 24);
    lv_obj_set_scrollable(out->indicator, false);
    lv_obj_set_style_radius(out->indicator, 2, 0);
    lv_obj_set_style_bg_color(out->indicator, lv_color_hex(0xFF9500), 0);
    lv_obj_set_style_bg_opa(out->indicator, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(out->indicator, 0, 0);

    out->lbl_name = lv_label_create(row);
    lv_obj_set_flex_grow(out->lbl_name, 1);
    lv_obj_set_style_text_font(out->lbl_name, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(out->lbl_name, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(out->lbl_name, name);

    out->lbl_val = lv_label_create(row);
    lv_obj_set_style_text_font(out->lbl_val, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(out->lbl_val, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(out->lbl_val, "-");

    out->row = row;
}

lv_obj_t *screen_settings_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(scr, UI_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(scr, UI_PAD_VER, 0);
    lv_obj_set_style_pad_row(scr, 8, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    /* Top bar (28px) */
    lv_obj_t *header = lv_obj_create(scr);
    lv_obj_set_size(header, lv_pct(100), 28);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl_title = lv_label_create(header);
    lv_obj_set_style_text_font(lbl_title, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(lbl_title, "Settings");

    s_set.lbl_ver = lv_label_create(header);
    lv_obj_set_style_text_font(s_set.lbl_ver, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_set.lbl_ver, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_set.lbl_ver, "v1.0");

    /* Setting rows */
    lv_obj_t *rows_box = lv_obj_create(scr);
    lv_obj_set_width(rows_box, lv_pct(100));
    lv_obj_set_flex_grow(rows_box, 1);
    lv_obj_set_scrollable(rows_box, false);
    lv_obj_set_style_bg_opa(rows_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(rows_box, 0, 0);
    lv_obj_set_style_pad_all(rows_box, 0, 0);
    lv_obj_set_style_pad_row(rows_box, 4, 0);
    lv_obj_set_flex_flow(rows_box, LV_FLEX_FLOW_COLUMN);

    create_setting_row(rows_box, &s_set.rows[0], "Accent Theme");
    create_setting_row(rows_box, &s_set.rows[1], "Brightness");
    create_setting_row(rows_box, &s_set.rows[2], "Sleep Timer");
    create_setting_row(rows_box, &s_set.rows[3], "3D Space DSP");

    /* Device Info Card */
    lv_obj_t *about = lv_obj_create(scr);
    lv_obj_set_size(about, lv_pct(100), 62);
    lv_obj_set_scrollable(about, false);
    lv_obj_set_style_radius(about, 10, 0);
    lv_obj_set_style_bg_color(about, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(about, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(about, 1, 0);
    lv_obj_set_style_border_color(about, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_hor(about, 12, 0);
    lv_obj_set_style_pad_ver(about, 8, 0);
    lv_obj_set_style_pad_row(about, 3, 0);
    lv_obj_set_flex_flow(about, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(about, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    s_set.lbl_hw_accent = lv_label_create(about);
    lv_obj_set_style_text_font(s_set.lbl_hw_accent, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_set.lbl_hw_accent, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_set.lbl_hw_accent, "Espune S3 HiFi DAP");

    lv_obj_t *hw_sub1 = lv_label_create(about);
    lv_obj_set_style_text_font(hw_sub1, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(hw_sub1, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(hw_sub1, "ESP32-S3  |  ST7789 240x320");

    lv_obj_t *hw_sub2 = lv_label_create(about);
    lv_obj_set_style_text_font(hw_sub2, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(hw_sub2, lv_color_hex(UI_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(hw_sub2, "I2S 16-bit 44.1kHz  |  LVGL 9");

    s_set.root = scr;
    return scr;
}

void screen_settings_render(const ui_state_t *state, uint8_t selected_row) {
    if (s_set.root == NULL || state == NULL) {
        return;
    }

    lv_color_t accent = ui_theme_accent(state->theme);
    lv_obj_set_style_text_color(s_set.lbl_ver, accent, 0);
    lv_obj_set_style_text_color(s_set.lbl_hw_accent, accent, 0);

    lv_label_set_text(s_set.rows[0].lbl_val, ui_theme_name(state->theme));
    lv_label_set_text_fmt(s_set.rows[1].lbl_val, "%u%%", (unsigned)state->brightness_pct);
    if (state->sleep_timer_min == 0) {
        lv_label_set_text(s_set.rows[2].lbl_val, "Off");
    } else {
        lv_label_set_text_fmt(s_set.rows[2].lbl_val, "%u min", (unsigned)state->sleep_timer_min);
    }
    lv_label_set_text(s_set.rows[3].lbl_val, state->space3d_enabled ? "ON" : "OFF");

    for (uint8_t i = 0; i < SETTINGS_ROW_COUNT; ++i) {
        bool focused = (i == selected_row);
        lv_obj_set_style_bg_opa(
            s_set.rows[i].row,
            focused ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);
        lv_obj_set_style_bg_color(s_set.rows[i].indicator, accent, 0);
        lv_obj_set_style_bg_opa(
            s_set.rows[i].indicator,
            focused ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);
        lv_obj_set_style_text_color(
            s_set.rows[i].lbl_val,
            focused ? accent : lv_color_hex(UI_COLOR_TEXT_SUB),
            0);
    }
}
