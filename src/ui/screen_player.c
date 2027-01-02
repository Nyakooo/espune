#include "ui_screens.h"
#include "ui_theme.h"

#include <stddef.h>

#define TOP_BAR_H         26
#define COVER_SIZE        140
#define PROGRESS_BAR_H    6

typedef struct {
    lv_obj_t *root;
    lv_obj_t *lbl_format;
    lv_obj_t *lbl_volume;
    lv_obj_t *cover_card;
    lv_obj_t *vinyl_hub;
    lv_obj_t *lbl_track_idx;
    lv_obj_t *lbl_heart;
    lv_obj_t *spec_bars[UI_SPECTRUM_BARS];
    lv_obj_t *lbl_title;
    lv_obj_t *lbl_artist;
    lv_obj_t *chip_mode;
    lv_obj_t *lbl_mode;
    lv_obj_t *chip_eq;
    lv_obj_t *lbl_eq;
    lv_obj_t *chip_3d;
    lv_obj_t *lbl_3d;
    lv_obj_t *bar_progress;
    lv_obj_t *lbl_elapsed;
    lv_obj_t *lbl_play_icon;
    lv_obj_t *lbl_duration;

    const char *last_title;
    const char *last_artist;
} player_widgets_t;

static player_widgets_t s_ui;

static void format_mmss(char *buf, size_t buf_size, uint32_t total_sec) {
    uint32_t mins = total_sec / 60U;
    uint32_t secs = total_sec % 60U;
    lv_snprintf(buf, buf_size, "%02lu:%02lu",
                (unsigned long)mins, (unsigned long)secs);
}

static lv_obj_t *create_chip(lv_obj_t *parent, lv_obj_t **out_label, const char *text) {
    lv_obj_t *pill = lv_obj_create(parent);
    lv_obj_set_size(pill, LV_SIZE_CONTENT, 18);
    lv_obj_set_scrollable(pill, false);
    lv_obj_set_style_radius(pill, 4, 0);
    lv_obj_set_style_bg_color(pill, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(pill, 1, 0);
    lv_obj_set_style_border_color(pill, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_hor(pill, 6, 0);
    lv_obj_set_style_pad_ver(pill, 0, 0);
    lv_obj_set_flex_flow(pill, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl = lv_label_create(pill);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(lbl, text);
    *out_label = lbl;
    return pill;
}

static lv_obj_t *create_cover_stage(lv_obj_t *parent) {
    lv_obj_t *cover = lv_obj_create(parent);
    lv_obj_set_size(cover, COVER_SIZE, COVER_SIZE);
    lv_obj_set_scrollable(cover, false);
    lv_obj_set_style_radius(cover, 12, 0);
    lv_obj_set_style_bg_color(cover, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cover, 1, 0);
    lv_obj_set_style_border_color(cover, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_all(cover, 0, 0);

    /* Minimalist vinyl disc shifted slightly upward to leave room for spectrum */
    lv_obj_t *disc = lv_obj_create(cover);
    lv_obj_set_size(disc, 94, 94);
    lv_obj_set_scrollable(disc, false);
    lv_obj_set_style_radius(disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(disc, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(disc, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(disc, 2, 0);
    lv_obj_set_style_border_color(disc, lv_color_hex(UI_COLOR_BORDER), 0);
    lv_obj_set_style_pad_all(disc, 0, 0);
    lv_obj_align(disc, LV_ALIGN_TOP_MID, 0, 14);

    lv_obj_t *groove1 = lv_obj_create(disc);
    lv_obj_set_size(groove1, 70, 70);
    lv_obj_set_scrollable(groove1, false);
    lv_obj_set_style_radius(groove1, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(groove1, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(groove1, 1, 0);
    lv_obj_set_style_border_color(groove1, lv_color_hex(0x282D3B), 0);
    lv_obj_center(groove1);

    lv_obj_t *groove2 = lv_obj_create(disc);
    lv_obj_set_size(groove2, 50, 50);
    lv_obj_set_scrollable(groove2, false);
    lv_obj_set_style_radius(groove2, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(groove2, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(groove2, 1, 0);
    lv_obj_set_style_border_color(groove2, lv_color_hex(0x222633), 0);
    lv_obj_center(groove2);

    s_ui.vinyl_hub = lv_obj_create(disc);
    lv_obj_set_size(s_ui.vinyl_hub, 32, 32);
    lv_obj_set_scrollable(s_ui.vinyl_hub, false);
    lv_obj_set_style_radius(s_ui.vinyl_hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ui.vinyl_hub, lv_color_hex(0xFF9500), 0);
    lv_obj_set_style_bg_opa(s_ui.vinyl_hub, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_ui.vinyl_hub, 0, 0);
    lv_obj_center(s_ui.vinyl_hub);

    lv_obj_t *spindle = lv_obj_create(s_ui.vinyl_hub);
    lv_obj_set_size(spindle, 8, 8);
    lv_obj_set_scrollable(spindle, false);
    lv_obj_set_style_radius(spindle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(spindle, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(spindle, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(spindle, 0, 0);
    lv_obj_center(spindle);

    /* Top-left track index & top-right favorite indicator */
    s_ui.lbl_track_idx = lv_label_create(cover);
    lv_obj_set_style_text_font(s_ui.lbl_track_idx, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_ui.lbl_track_idx, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_ui.lbl_track_idx, "01/08");
    lv_obj_align(s_ui.lbl_track_idx, LV_ALIGN_TOP_LEFT, 8, 6);

    s_ui.lbl_heart = lv_label_create(cover);
    lv_obj_set_style_text_font(s_ui.lbl_heart, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.lbl_heart, lv_color_hex(UI_COLOR_TEXT_MUTED), 0);
    lv_label_set_text(s_ui.lbl_heart, LV_SYMBOL_OK);
    lv_obj_align(s_ui.lbl_heart, LV_ALIGN_TOP_RIGHT, -8, 5);

    /* Live 12-band spectrum visualizer along the bottom edge of the cover */
    lv_obj_t *spec_row = lv_obj_create(cover);
    lv_obj_set_size(spec_row, COVER_SIZE - 16, 26);
    lv_obj_set_scrollable(spec_row, false);
    lv_obj_set_style_bg_opa(spec_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(spec_row, 0, 0);
    lv_obj_set_style_pad_all(spec_row, 0, 0);
    lv_obj_set_style_pad_column(spec_row, 3, 0);
    lv_obj_set_flex_flow(spec_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(spec_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_align(spec_row, LV_ALIGN_BOTTOM_MID, 0, -6);

    for (int i = 0; i < UI_SPECTRUM_BARS; ++i) {
        lv_obj_t *bar = lv_obj_create(spec_row);
        lv_obj_set_size(bar, 7, 4);
        lv_obj_set_scrollable(bar, false);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(0xFF9500), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(bar, 0, 0);
        lv_obj_set_style_pad_all(bar, 0, 0);
        s_ui.spec_bars[i] = bar;
    }

    s_ui.cover_card = cover;
    return cover;
}

lv_obj_t *screen_player_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(scr, UI_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(scr, UI_PAD_VER, 0);
    lv_obj_set_style_pad_row(scr, 0, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scr, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    /* Top status bar: format/spec left, volume right */
    lv_obj_t *top_bar = lv_obj_create(scr);
    lv_obj_set_size(top_bar, lv_pct(100), TOP_BAR_H);
    lv_obj_set_scrollable(top_bar, false);
    lv_obj_set_style_bg_opa(top_bar, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(top_bar, 0, 0);
    lv_obj_set_style_pad_all(top_bar, 0, 0);
    lv_obj_set_flex_flow(top_bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top_bar, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *fmt_pill = lv_obj_create(top_bar);
    lv_obj_set_size(fmt_pill, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_scrollable(fmt_pill, false);
    lv_obj_set_style_bg_color(fmt_pill, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(fmt_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(fmt_pill, 4, 0);
    lv_obj_set_style_border_width(fmt_pill, 0, 0);
    lv_obj_set_style_pad_hor(fmt_pill, 6, 0);
    lv_obj_set_style_pad_ver(fmt_pill, 2, 0);

    s_ui.lbl_format = lv_label_create(fmt_pill);
    lv_obj_set_style_text_font(s_ui.lbl_format, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_ui.lbl_format, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_ui.lbl_format, "FLAC 24/96");

    s_ui.lbl_volume = lv_label_create(top_bar);
    lv_obj_set_style_text_font(s_ui.lbl_volume, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.lbl_volume, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_ui.lbl_volume, "VOL 65%");

    /* 140x140 Cover + Live Spectrum Stage */
    create_cover_stage(scr);

    /* Title + Artist/Album */
    lv_obj_t *meta_box = lv_obj_create(scr);
    lv_obj_set_size(meta_box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(meta_box, false);
    lv_obj_set_style_bg_opa(meta_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(meta_box, 0, 0);
    lv_obj_set_style_pad_all(meta_box, 0, 0);
    lv_obj_set_style_pad_row(meta_box, 2, 0);
    lv_obj_set_flex_flow(meta_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(meta_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_ui.lbl_title = lv_label_create(meta_box);
    lv_obj_set_width(s_ui.lbl_title, lv_pct(100));
    lv_label_set_long_mode(s_ui.lbl_title, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(s_ui.lbl_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_ui.lbl_title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(s_ui.lbl_title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(s_ui.lbl_title, "No Track");

    s_ui.lbl_artist = lv_label_create(meta_box);
    lv_obj_set_width(s_ui.lbl_artist, lv_pct(100));
    lv_label_set_long_mode(s_ui.lbl_artist, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(s_ui.lbl_artist, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_ui.lbl_artist, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.lbl_artist, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_ui.lbl_artist, "-");

    /* Mode / EQ / 3D Space telemetry chips */
    lv_obj_t *chips_row = lv_obj_create(scr);
    lv_obj_set_size(chips_row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(chips_row, false);
    lv_obj_set_style_bg_opa(chips_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(chips_row, 0, 0);
    lv_obj_set_style_pad_all(chips_row, 0, 0);
    lv_obj_set_style_pad_column(chips_row, 6, 0);
    lv_obj_set_flex_flow(chips_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chips_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_ui.chip_mode = create_chip(chips_row, &s_ui.lbl_mode, "ALL");
    s_ui.chip_eq   = create_chip(chips_row, &s_ui.lbl_eq,   "FLAT");
    s_ui.chip_3d   = create_chip(chips_row, &s_ui.lbl_3d,   "3D SPACE");

    /* Bottom: 6px accent progress bar + time + play/pause state */
    lv_obj_t *bottom_box = lv_obj_create(scr);
    lv_obj_set_size(bottom_box, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(bottom_box, false);
    lv_obj_set_style_bg_opa(bottom_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bottom_box, 0, 0);
    lv_obj_set_style_pad_all(bottom_box, 0, 0);
    lv_obj_set_style_pad_row(bottom_box, 6, 0);
    lv_obj_set_flex_flow(bottom_box, LV_FLEX_FLOW_COLUMN);

    s_ui.bar_progress = lv_bar_create(bottom_box);
    lv_obj_set_size(s_ui.bar_progress, lv_pct(100), PROGRESS_BAR_H);
    lv_bar_set_range(s_ui.bar_progress, 0, 1000);
    lv_obj_set_style_bg_color(s_ui.bar_progress, lv_color_hex(UI_COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ui.bar_progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.bar_progress, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ui.bar_progress, 3, LV_PART_INDICATOR);

    lv_obj_t *status_row = lv_obj_create(bottom_box);
    lv_obj_set_size(status_row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_scrollable(status_row, false);
    lv_obj_set_style_bg_opa(status_row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(status_row, 0, 0);
    lv_obj_set_style_pad_all(status_row, 0, 0);
    lv_obj_set_flex_flow(status_row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(status_row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    s_ui.lbl_elapsed = lv_label_create(status_row);
    lv_obj_set_style_text_font(s_ui.lbl_elapsed, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.lbl_elapsed, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_ui.lbl_elapsed, "00:00");

    s_ui.lbl_play_icon = lv_label_create(status_row);
    lv_obj_set_style_text_font(s_ui.lbl_play_icon, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_ui.lbl_play_icon, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_ui.lbl_play_icon, LV_SYMBOL_PLAY);

    s_ui.lbl_duration = lv_label_create(status_row);
    lv_obj_set_style_text_font(s_ui.lbl_duration, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ui.lbl_duration, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    lv_label_set_text(s_ui.lbl_duration, "00:00");

    s_ui.root = scr;
    s_ui.last_title = NULL;
    s_ui.last_artist = NULL;
    return scr;
}

void screen_player_render(const ui_state_t *state) {
    if (s_ui.root == NULL || state == NULL) {
        return;
    }

    lv_color_t accent = ui_theme_accent(state->theme);
    lv_obj_set_style_text_color(s_ui.lbl_format, accent, 0);
    lv_obj_set_style_bg_color(s_ui.bar_progress, accent, LV_PART_INDICATOR);

    const char *title = "No Track";
    const char *artist = "-";
    const char *album = NULL;
    const char *format = "FLAC";
    const char *spec = "16/44.1";
    uint32_t duration = state->duration_sec;
    uint32_t cover_tint = ui_theme_accent_hex(state->theme);
    bool is_fav = false;

    if (state->tracks != NULL && state->track_count > 0 &&
        state->current_track_index < state->track_count) {
        const ui_track_info_t *trk = &state->tracks[state->current_track_index];
        if (trk->title) title = trk->title;
        if (trk->artist) artist = trk->artist;
        album = trk->album;
        if (trk->format) format = trk->format;
        if (trk->spec) spec = trk->spec;
        if (duration == 0) duration = trk->duration_sec;
        if (trk->cover_color != 0) cover_tint = trk->cover_color;
        is_fav = trk->is_favorite;

        lv_label_set_text_fmt(s_ui.lbl_track_idx, "%02u/%02u",
                              (unsigned)(state->current_track_index + 1U),
                              (unsigned)state->track_count);
    } else {
        lv_label_set_text(s_ui.lbl_track_idx, "00/00");
    }

    lv_label_set_text_fmt(s_ui.lbl_format, "%s %s", format, spec);
    lv_label_set_text_fmt(s_ui.lbl_volume, "VOL %u%%",
                          (unsigned)(state->volume_pct > 100U ? 100U : state->volume_pct));

    lv_obj_set_style_bg_color(s_ui.vinyl_hub, lv_color_hex(cover_tint), 0);
    lv_label_set_text(s_ui.lbl_heart, is_fav ? LV_SYMBOL_CHARGE : "");
    lv_obj_set_style_text_color(
        s_ui.lbl_heart,
        lv_color_hex(is_fav ? UI_COLOR_HEART : UI_COLOR_TEXT_MUTED),
        0);

    /* Update live 12-band spectrum bars */
    for (int i = 0; i < UI_SPECTRUM_BARS; ++i) {
        uint8_t level = state->spectrum[i];
        if (level > 100U) level = 100U;
        int32_t bar_h = 3 + ((int32_t)level * 22) / 100;
        lv_obj_set_height(s_ui.spec_bars[i], bar_h);
        lv_obj_set_style_bg_color(s_ui.spec_bars[i], accent, 0);
        lv_obj_set_style_bg_opa(
            s_ui.spec_bars[i],
            state->is_playing ? LV_OPA_COVER : LV_OPA_40,
            0);
    }

    if (s_ui.last_title != title) {
        lv_label_set_text(s_ui.lbl_title, title);
        s_ui.last_title = title;
    }
    if (s_ui.last_artist != artist) {
        if (album != NULL) {
            lv_label_set_text_fmt(s_ui.lbl_artist, "%s  -  %s", artist, album);
        } else {
            lv_label_set_text(s_ui.lbl_artist, artist);
        }
        s_ui.last_artist = artist;
    }

    /* Telemetry chips */
    lv_label_set_text(s_ui.lbl_mode, ui_play_mode_short(state->play_mode));
    lv_label_set_text(s_ui.lbl_eq, ui_eq_name(state->eq_preset));
    lv_label_set_text(s_ui.lbl_3d, state->space3d_enabled ? "3D ON" : "3D OFF");
    lv_obj_set_style_border_color(
        s_ui.chip_3d,
        state->space3d_enabled ? accent : lv_color_hex(UI_COLOR_BORDER),
        0);
    lv_obj_set_style_text_color(
        s_ui.lbl_3d,
        state->space3d_enabled ? accent : lv_color_hex(UI_COLOR_TEXT_SUB),
        0);

    if (state->is_playing) {
        lv_label_set_text(s_ui.lbl_play_icon, LV_SYMBOL_PAUSE);
        lv_obj_set_style_text_color(s_ui.lbl_play_icon, accent, 0);
    } else {
        lv_label_set_text(s_ui.lbl_play_icon, LV_SYMBOL_PLAY);
        lv_obj_set_style_text_color(s_ui.lbl_play_icon, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
    }

    int32_t permille = 0;
    if (duration > 0) {
        uint32_t clamped = (state->position_sec > duration) ? duration : state->position_sec;
        permille = (int32_t)((clamped * 1000U) / duration);
    }
    lv_bar_set_value(s_ui.bar_progress, permille, LV_ANIM_OFF);

    char time_buf[16];
    format_mmss(time_buf, sizeof(time_buf), state->position_sec);
    lv_label_set_text(s_ui.lbl_elapsed, time_buf);
    format_mmss(time_buf, sizeof(time_buf), duration);
    lv_label_set_text(s_ui.lbl_duration, time_buf);
}
