#include "ui_screens.h"
#include "ui_theme.h"

#include <stddef.h>

#define DSP_ROW_COUNT 5
#define EQ_BAND_COUNT 5

typedef struct {
    lv_obj_t *row;
    lv_obj_t *indicator;
    lv_obj_t *lbl_name;
    lv_obj_t *lbl_val;
} dsp_row_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *lbl_badge;
    lv_obj_t *eq_bars[EQ_BAND_COUNT];
    dsp_row_t rows[DSP_ROW_COUNT];
} dsp_widgets_t;

static dsp_widgets_t s_dsp;

static void create_dsp_row(lv_obj_t *parent, dsp_row_t *out, const char *name) {
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_set_size(row, lv_pct(100), 34);
    lv_obj_set_scrollable(row, false);
    lv_obj_set_style_radius(row, 8, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_left(row, 0, 0);
    lv_obj_set_style_pad_right(row, 10, 0);
    lv_obj_set_style_pad_ver(row, 4, 0);
    lv_obj_set_style_pad_column(row, 8, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    out->indicator = lv_obj_create(row);
    lv_obj_set_size(out->indicator, 3, 20);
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

lv_obj_t *screen_dsp_create(void) {
    static const char *kBandLabels[EQ_BAND_COUNT] = {"60", "230", "910", "3.6k", "14k"};

    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(scr, UI_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(scr, UI_PAD_VER, 0);
    lv_obj_set_style_pad_row(scr, 8, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    /* Header (28px) */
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
    lv_label_set_text(lbl_title, "Sound & DSP");

    s_dsp.lbl_badge = lv_label_create(header);
    lv_obj_set_style_text_font(s_dsp.lbl_badge, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_dsp.lbl_badge, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_dsp.lbl_badge, "Flat");

    /* 5-Band EQ Visual Preview Card */
    lv_obj_t *eq_card = lv_obj_create(scr);
    lv_obj_set_size(eq_card, lv_pct(100), 74);
    lv_obj_set_scrollable(eq_card, false);
    lv_obj_set_style_radius(eq_card, 10, 0);
    lv_obj_set_style_bg_color(eq_card, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(eq_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(eq_card, 1, 0);
    lv_obj_set_style_border_color(eq_card, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_hor(eq_card, 12, 0);
    lv_obj_set_style_pad_ver(eq_card, 8, 0);
    lv_obj_set_flex_flow(eq_card, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(eq_card, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);

    for (int i = 0; i < EQ_BAND_COUNT; ++i) {
        lv_obj_t *col = lv_obj_create(eq_card);
        lv_obj_set_size(col, 32, lv_pct(100));
        lv_obj_set_scrollable(col, false);
        lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(col, 0, 0);
        lv_obj_set_style_pad_all(col, 0, 0);
        lv_obj_set_style_pad_row(col, 4, 0);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(col, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *bar = lv_bar_create(col);
        lv_obj_set_size(bar, 8, 38);
        lv_bar_set_range(bar, 0, 100);
        lv_obj_set_style_bg_color(bar, lv_color_hex(UI_COLOR_BG), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_radius(bar, 3, LV_PART_MAIN);
        lv_obj_set_style_radius(bar, 3, LV_PART_INDICATOR);
        s_dsp.eq_bars[i] = bar;

        lv_obj_t *lbl = lv_label_create(col);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
        lv_label_set_text(lbl, kBandLabels[i]);
    }

    /* Interactive DSP controls */
    lv_obj_t *rows_box = lv_obj_create(scr);
    lv_obj_set_width(rows_box, lv_pct(100));
    lv_obj_set_flex_grow(rows_box, 1);
    lv_obj_set_scrollable(rows_box, false);
    lv_obj_set_style_bg_opa(rows_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(rows_box, 0, 0);
    lv_obj_set_style_pad_all(rows_box, 0, 0);
    lv_obj_set_style_pad_row(rows_box, 2, 0);
    lv_obj_set_flex_flow(rows_box, LV_FLEX_FLOW_COLUMN);

    create_dsp_row(rows_box, &s_dsp.rows[0], "3D Space DSP");
    create_dsp_row(rows_box, &s_dsp.rows[1], "EQ Preset");
    create_dsp_row(rows_box, &s_dsp.rows[2], "Play Mode");
    create_dsp_row(rows_box, &s_dsp.rows[3], "Amp Gain");
    create_dsp_row(rows_box, &s_dsp.rows[4], "Favorite Track");

    s_dsp.root = scr;
    return scr;
}

void screen_dsp_render(const ui_state_t *state, uint8_t selected_row) {
    if (s_dsp.root == NULL || state == NULL) {
        return;
    }

    lv_color_t accent = ui_theme_accent(state->theme);
    lv_obj_set_style_text_color(s_dsp.lbl_badge, accent, 0);
    lv_label_set_text(s_dsp.lbl_badge, ui_eq_name(state->eq_preset));

    int8_t bands[EQ_BAND_COUNT];
    ui_eq_bands(state->eq_preset, bands);
    for (int i = 0; i < EQ_BAND_COUNT; ++i) {
        lv_bar_set_value(s_dsp.eq_bars[i], bands[i], LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s_dsp.eq_bars[i], accent, LV_PART_INDICATOR);
    }

    bool is_fav = false;
    if (state->tracks != NULL && state->track_count > 0 &&
        state->current_track_index < state->track_count) {
        is_fav = state->tracks[state->current_track_index].is_favorite;
    }

    lv_label_set_text(s_dsp.rows[0].lbl_val, state->space3d_enabled ? "ON" : "OFF");
    lv_label_set_text(s_dsp.rows[1].lbl_val, ui_eq_name(state->eq_preset));
    lv_label_set_text(s_dsp.rows[2].lbl_val, ui_play_mode_name(state->play_mode));
    lv_label_set_text(s_dsp.rows[3].lbl_val, state->high_gain ? "High" : "Low");
    lv_label_set_text(s_dsp.rows[4].lbl_val, is_fav ? "Saved" : "Off");

    for (uint8_t i = 0; i < DSP_ROW_COUNT; ++i) {
        bool focused = (i == selected_row);
        lv_obj_set_style_bg_opa(
            s_dsp.rows[i].row,
            focused ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);
        lv_obj_set_style_bg_color(s_dsp.rows[i].indicator, accent, 0);
        lv_obj_set_style_bg_opa(
            s_dsp.rows[i].indicator,
            focused ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);
        lv_obj_set_style_text_color(
            s_dsp.rows[i].lbl_val,
            focused ? accent : lv_color_hex(UI_COLOR_TEXT_SUB),
            0);
    }
}
