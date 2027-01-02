#include "ui_screens.h"
#include "ui_theme.h"

#include <stddef.h>

#define HOME_TILE_COUNT 4

typedef struct {
    lv_obj_t *card;
    lv_obj_t *lbl_icon;
    lv_obj_t *lbl_title;
    lv_obj_t *lbl_sub;
} home_tile_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *lbl_brand;
    lv_obj_t *lbl_sys;
    lv_obj_t *np_card;
    lv_obj_t *np_title;
    lv_obj_t *np_meta;
    lv_obj_t *np_status;
    lv_obj_t *np_bar;
    home_tile_t tiles[HOME_TILE_COUNT];
    const char *last_np_title;
} home_widgets_t;

static home_widgets_t s_home;

static lv_obj_t *create_tile(lv_obj_t *parent, home_tile_t *out,
                             const char *icon, const char *title, const char *sub) {
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, 100, 82);
    lv_obj_set_scrollable(card, false);
    lv_obj_set_style_radius(card, 10, 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_all(card, 10, 0);
    lv_obj_set_style_pad_row(card, 4, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    out->lbl_icon = lv_label_create(card);
    lv_obj_set_style_text_font(out->lbl_icon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(out->lbl_icon, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(out->lbl_icon, icon);

    lv_obj_t *txt = lv_obj_create(card);
    lv_obj_set_size(txt, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(txt, false);
    lv_obj_set_style_bg_opa(txt, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(txt, 0, 0);
    lv_obj_set_style_pad_all(txt, 0, 0);
    lv_obj_set_style_pad_row(txt, 1, 0);
    lv_obj_set_flex_flow(txt, LV_FLEX_FLOW_COLUMN);

    out->lbl_title = lv_label_create(txt);
    lv_obj_set_width(out->lbl_title, lv_pct(100));
    lv_label_set_long_mode(out->lbl_title, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(out->lbl_title, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(out->lbl_title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(out->lbl_title, title);

    out->lbl_sub = lv_label_create(txt);
    lv_obj_set_width(out->lbl_sub, lv_pct(100));
    lv_label_set_long_mode(out->lbl_sub, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(out->lbl_sub, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(out->lbl_sub, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(out->lbl_sub, sub);

    out->card = card;
    return card;
}

lv_obj_t *screen_home_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(scr, UI_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(scr, UI_PAD_VER, 0);
    lv_obj_set_style_pad_row(scr, 10, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    /* Top bar (28px): brand + volume/battery */
    lv_obj_t *top = lv_obj_create(scr);
    lv_obj_set_size(top, lv_pct(100), 28);
    lv_obj_set_scrollable(top, false);
    lv_obj_set_style_bg_opa(top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top, 0, 0);
    lv_obj_set_style_pad_all(top, 0, 0);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_home.lbl_brand = lv_label_create(top);
    lv_obj_set_style_text_font(s_home.lbl_brand, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_home.lbl_brand, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(s_home.lbl_brand, "ESPUNE");

    s_home.lbl_sys = lv_label_create(top);
    lv_obj_set_style_text_font(s_home.lbl_sys, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_home.lbl_sys, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_home.lbl_sys, "VOL 65%  " LV_SYMBOL_BATTERY_3);

    /* Live Now Playing Banner */
    s_home.np_card = lv_obj_create(scr);
    lv_obj_set_size(s_home.np_card, lv_pct(100), 66);
    lv_obj_set_scrollable(s_home.np_card, false);
    lv_obj_set_style_radius(s_home.np_card, 10, 0);
    lv_obj_set_style_bg_color(s_home.np_card, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(s_home.np_card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_home.np_card, 1, 0);
    lv_obj_set_style_border_color(s_home.np_card, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_hor(s_home.np_card, 10, 0);
    lv_obj_set_style_pad_ver(s_home.np_card, 8, 0);
    lv_obj_set_style_pad_row(s_home.np_card, 6, 0);
    lv_obj_set_flex_flow(s_home.np_card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_home.np_card, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

    lv_obj_t *np_top = lv_obj_create(s_home.np_card);
    lv_obj_set_size(np_top, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(np_top, false);
    lv_obj_set_style_bg_opa(np_top, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(np_top, 0, 0);
    lv_obj_set_style_pad_all(np_top, 0, 0);
    lv_obj_set_style_pad_column(np_top, 8, 0);
    lv_obj_set_flex_flow(np_top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(np_top, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *np_txt = lv_obj_create(np_top);
    lv_obj_set_height(np_txt, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(np_txt, 1);
    lv_obj_set_scrollable(np_txt, false);
    lv_obj_set_style_bg_opa(np_txt, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(np_txt, 0, 0);
    lv_obj_set_style_pad_all(np_txt, 0, 0);
    lv_obj_set_style_pad_row(np_txt, 2, 0);
    lv_obj_set_flex_flow(np_txt, LV_FLEX_FLOW_COLUMN);

    s_home.np_title = lv_label_create(np_txt);
    lv_obj_set_width(s_home.np_title, lv_pct(100));
    lv_label_set_long_mode(s_home.np_title, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_font(s_home.np_title, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_home.np_title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(s_home.np_title, "No Track");

    s_home.np_meta = lv_label_create(np_txt);
    lv_obj_set_width(s_home.np_meta, lv_pct(100));
    lv_label_set_long_mode(s_home.np_meta, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(s_home.np_meta, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_home.np_meta, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_home.np_meta, "Ready");

    s_home.np_status = lv_label_create(np_top);
    lv_obj_set_style_text_font(s_home.np_status, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_home.np_status, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_home.np_status, LV_SYMBOL_AUDIO);

    s_home.np_bar = lv_bar_create(s_home.np_card);
    lv_obj_set_size(s_home.np_bar, lv_pct(100), 4);
    lv_bar_set_range(s_home.np_bar, 0, 1000);
    lv_obj_set_style_bg_color(s_home.np_bar, lv_color_hex(UI_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_home.np_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_home.np_bar, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(s_home.np_bar, 2, LV_PART_INDICATOR);

    /* 2x2 Navigation Grid */
    lv_obj_t *row1 = lv_obj_create(scr);
    lv_obj_set_size(row1, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(row1, false);
    lv_obj_set_style_bg_opa(row1, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row1, 0, 0);
    lv_obj_set_style_pad_all(row1, 0, 0);
    lv_obj_set_flex_flow(row1, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row1, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_tile(row1, &s_home.tiles[0], LV_SYMBOL_PLAY,     "Now Playing", "HiFi Stage");
    create_tile(row1, &s_home.tiles[1], LV_SYMBOL_LIST,     "Library",     "0 Tracks");

    lv_obj_t *row2 = lv_obj_create(scr);
    lv_obj_set_size(row2, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(row2, false);
    lv_obj_set_style_bg_opa(row2, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row2, 0, 0);
    lv_obj_set_style_pad_all(row2, 0, 0);
    lv_obj_set_flex_flow(row2, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row2, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    create_tile(row2, &s_home.tiles[2], LV_SYMBOL_VOLUME_MAX, "Sound & DSP", "3D / EQ");
    create_tile(row2, &s_home.tiles[3], LV_SYMBOL_SETTINGS,   "Settings",    "System");

    s_home.root = scr;
    s_home.last_np_title = NULL;
    return scr;
}

void screen_home_render(const ui_state_t *state, uint8_t selected_tile) {
    if (s_home.root == NULL || state == NULL) {
        return;
    }

    lv_color_t accent = ui_theme_accent(state->theme);
    lv_obj_set_style_text_color(s_home.lbl_brand, accent, 0);
    lv_obj_set_style_text_color(s_home.np_status, accent, 0);
    lv_obj_set_style_bg_color(s_home.np_bar, accent, LV_PART_INDICATOR);

    lv_label_set_text_fmt(s_home.lbl_sys, "VOL %u%%  %u%%",
                          (unsigned)state->volume_pct,
                          (unsigned)state->battery_pct);

    const char *title = "No Track";
    const char *artist = "-";
    const char *fmt = "FLAC";
    uint32_t dur = state->duration_sec;

    if (state->tracks != NULL && state->track_count > 0 &&
        state->current_track_index < state->track_count) {
        const ui_track_info_t *trk = &state->tracks[state->current_track_index];
        if (trk->title) title = trk->title;
        if (trk->artist) artist = trk->artist;
        if (trk->format) fmt = trk->format;
        if (dur == 0) dur = trk->duration_sec;
    }

    if (s_home.last_np_title != title) {
        lv_label_set_text(s_home.np_title, title);
        s_home.last_np_title = title;
    }
    lv_label_set_text_fmt(s_home.np_meta, "%s  |  %s", artist, fmt);
    lv_label_set_text(s_home.np_status, state->is_playing ? LV_SYMBOL_AUDIO : LV_SYMBOL_PAUSE);

    int32_t permille = (dur > 0) ? (int32_t)((state->position_sec * 1000U) / dur) : 0;
    if (permille > 1000) permille = 1000;
    lv_bar_set_value(s_home.np_bar, permille, LV_ANIM_OFF);

    /* Dynamic tile subtitles */
    lv_label_set_text(s_home.tiles[0].lbl_sub, state->is_playing ? "Playing" : "Paused");
    lv_label_set_text_fmt(s_home.tiles[1].lbl_sub, "%u Tracks", (unsigned)state->track_count);
    lv_label_set_text_fmt(s_home.tiles[2].lbl_sub, "%s / %s",
                          state->space3d_enabled ? "3D ON" : "3D OFF",
                          ui_eq_name(state->eq_preset));
    lv_label_set_text(s_home.tiles[3].lbl_sub, ui_theme_name(state->theme));

    for (uint8_t i = 0; i < HOME_TILE_COUNT; ++i) {
        bool focused = (i == selected_tile);
        lv_obj_set_style_bg_color(
            s_home.tiles[i].card,
            lv_color_hex(focused ? UI_COLOR_CARD_ALT : UI_COLOR_CARD),
            0);
        lv_obj_set_style_border_width(s_home.tiles[i].card, focused ? 2 : 1, 0);
        lv_obj_set_style_border_color(
            s_home.tiles[i].card,
            focused ? accent : lv_color_hex(UI_COLOR_BORDER),
            0);
        lv_obj_set_style_text_color(
            s_home.tiles[i].lbl_icon,
            focused ? accent : lv_color_hex(UI_COLOR_TEXT_MAIN),
            0);
    }
}
