#include "ui_screens.h"
#include "ui_theme.h"

#include <stddef.h>

#define HEADER_H          32
#define ROW_H             48
#define INDICATOR_W       3

typedef struct {
    lv_obj_t *row;
    lv_obj_t *indicator;
    lv_obj_t *lbl_title;
    lv_obj_t *lbl_artist;
    lv_obj_t *lbl_right;
} list_row_t;

typedef struct {
    lv_obj_t *root;
    lv_obj_t *lbl_header_count;
    lv_obj_t *list_container;
    list_row_t rows[UI_MAX_TRACKS];
    uint16_t rendered_count;
    const ui_track_info_t *rendered_tracks;
} list_widgets_t;

static list_widgets_t s_list;

static void format_mmss(char *buf, size_t buf_size, uint32_t total_sec) {
    uint32_t mins = total_sec / 60U;
    uint32_t secs = total_sec % 60U;
    lv_snprintf(buf, buf_size, "%02lu:%02lu",
                (unsigned long)mins, (unsigned long)secs);
}

static void rebuild_rows(const ui_state_t *state) {
    lv_obj_clean(s_list.list_container);
    s_list.rendered_count = 0;
    s_list.rendered_tracks = state->tracks;

    if (state->tracks == NULL || state->track_count == 0) {
        lv_obj_t *empty = lv_label_create(s_list.list_container);
        lv_obj_set_style_text_font(empty, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(empty, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
        lv_label_set_text(empty, "Library is empty");
        return;
    }

    uint16_t count = state->track_count;
    if (count > UI_MAX_TRACKS) {
        count = UI_MAX_TRACKS;
    }

    for (uint16_t i = 0; i < count; ++i) {
        lv_obj_t *row = lv_obj_create(s_list.list_container);
        lv_obj_set_size(row, lv_pct(100), ROW_H);
        lv_obj_set_scrollable(row, false);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_bg_color(row, lv_color_hex(UI_COLOR_CARD), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(row, 0, 0);
        lv_obj_set_style_pad_left(row, 0, 0);
        lv_obj_set_style_pad_right(row, 8, 0);
        lv_obj_set_style_pad_ver(row, 6, 0);
        lv_obj_set_style_pad_column(row, 8, 0);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

        lv_obj_t *indicator = lv_obj_create(row);
        lv_obj_set_size(indicator, INDICATOR_W, 28);
        lv_obj_set_scrollable(indicator, false);
        lv_obj_set_style_radius(indicator, 2, 0);
        lv_obj_set_style_bg_color(indicator, lv_color_hex(0xFF9500), 0);
        lv_obj_set_style_bg_opa(indicator, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(indicator, 0, 0);
        lv_obj_set_style_pad_all(indicator, 0, 0);

        lv_obj_t *text_col = lv_obj_create(row);
        lv_obj_set_height(text_col, LV_SIZE_CONTENT);
        lv_obj_set_flex_grow(text_col, 1);
        lv_obj_set_scrollable(text_col, false);
        lv_obj_set_style_bg_opa(text_col, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(text_col, 0, 0);
        lv_obj_set_style_pad_all(text_col, 0, 0);
        lv_obj_set_style_pad_row(text_col, 2, 0);
        lv_obj_set_flex_flow(text_col, LV_FLEX_FLOW_COLUMN);

        lv_obj_t *title = lv_label_create(text_col);
        lv_obj_set_width(title, lv_pct(100));
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
        lv_label_set_text(title, state->tracks[i].title ? state->tracks[i].title : "Unknown");

        lv_obj_t *artist = lv_label_create(text_col);
        lv_obj_set_width(artist, lv_pct(100));
        lv_label_set_long_mode(artist, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(artist, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(artist, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
        lv_label_set_text_fmt(artist, "%s  |  %s",
                              state->tracks[i].artist ? state->tracks[i].artist : "-",
                              state->tracks[i].format ? state->tracks[i].format : "FLAC");

        lv_obj_t *right = lv_label_create(row);
        lv_obj_set_width(right, 38);
        lv_obj_set_style_text_align(right, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(right, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(right, lv_color_hex(UI_COLOR_TEXT_SUB), 0);

        char dur_buf[16];
        format_mmss(dur_buf, sizeof(dur_buf), state->tracks[i].duration_sec);
        lv_label_set_text(right, dur_buf);

        s_list.rows[i].row = row;
        s_list.rows[i].indicator = indicator;
        s_list.rows[i].lbl_title = title;
        s_list.rows[i].lbl_artist = artist;
        s_list.rows[i].lbl_right = right;
    }

    s_list.rendered_count = count;
}

lv_obj_t *screen_list_create(void) {
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_size(scr, UI_SCREEN_W, UI_SCREEN_H);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(scr, UI_PAD_HOR, 0);
    lv_obj_set_style_pad_ver(scr, UI_PAD_VER, 0);
    lv_obj_set_style_pad_row(scr, 8, 0);
    lv_obj_set_flex_flow(scr, LV_FLEX_FLOW_COLUMN);

    /* Top bar (32px) */
    lv_obj_t *header = lv_obj_create(scr);
    lv_obj_set_size(header, lv_pct(100), HEADER_H);
    lv_obj_set_scrollable(header, false);
    lv_obj_set_style_bg_opa(header, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(header, 0, 0);
    lv_obj_set_style_pad_all(header, 0, 0);
    lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lv_obj_t *lbl_header = lv_label_create(header);
    lv_obj_set_style_text_font(lbl_header, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl_header, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(lbl_header, "Music Library");

    s_list.lbl_header_count = lv_label_create(header);
    lv_obj_set_style_text_font(s_list.lbl_header_count, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_list.lbl_header_count, lv_color_hex(0xFF9500), 0);
    lv_label_set_text(s_list.lbl_header_count, "0 / 0");

    /* Scrollable track list (~5 rows x 48px) */
    s_list.list_container = lv_obj_create(scr);
    lv_obj_set_width(s_list.list_container, lv_pct(100));
    lv_obj_set_flex_grow(s_list.list_container, 1);
    lv_obj_set_style_bg_opa(s_list.list_container, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list.list_container, 0, 0);
    lv_obj_set_style_pad_all(s_list.list_container, 0, 0);
    lv_obj_set_style_pad_row(s_list.list_container, 4, 0);
    lv_obj_set_flex_flow(s_list.list_container, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollbar_mode(s_list.list_container, LV_SCROLLBAR_MODE_OFF);

    s_list.root = scr;
    s_list.rendered_count = 0;
    s_list.rendered_tracks = NULL;
    return scr;
}

void screen_list_render(const ui_state_t *state, uint16_t selected_index) {
    if (s_list.root == NULL || state == NULL) {
        return;
    }

    lv_color_t accent = ui_theme_accent(state->theme);
    lv_obj_set_style_text_color(s_list.lbl_header_count, accent, 0);

    if (s_list.rendered_tracks != state->tracks || s_list.rendered_count != state->track_count) {
        rebuild_rows(state);
    }

    if (s_list.rendered_count == 0) {
        lv_label_set_text(s_list.lbl_header_count, "0 / 0");
        return;
    }

    if (selected_index >= s_list.rendered_count) {
        selected_index = (uint16_t)(s_list.rendered_count - 1U);
    }

    lv_label_set_text_fmt(s_list.lbl_header_count, "%u / %u",
                          (unsigned)(selected_index + 1U),
                          (unsigned)s_list.rendered_count);

    for (uint16_t i = 0; i < s_list.rendered_count; ++i) {
        bool is_selected = (i == selected_index);
        bool is_current = (i == state->current_track_index);

        lv_obj_set_style_bg_opa(
            s_list.rows[i].row,
            is_selected ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);
        lv_obj_set_style_bg_color(s_list.rows[i].indicator, accent, 0);
        lv_obj_set_style_bg_opa(
            s_list.rows[i].indicator,
            is_selected ? LV_OPA_COVER : LV_OPA_TRANSP,
            0);

        if (is_current) {
            lv_obj_set_style_text_color(s_list.rows[i].lbl_title, accent, 0);
            lv_obj_set_style_text_color(s_list.rows[i].lbl_right, accent, 0);
            lv_label_set_text(s_list.rows[i].lbl_right, LV_SYMBOL_AUDIO);
        } else {
            char dur_buf[16];
            format_mmss(dur_buf, sizeof(dur_buf), state->tracks[i].duration_sec);
            lv_obj_set_style_text_color(s_list.rows[i].lbl_title, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
            lv_obj_set_style_text_color(s_list.rows[i].lbl_right, lv_color_hex(UI_COLOR_TEXT_SUB), 0);
            lv_label_set_text(s_list.rows[i].lbl_right, dur_buf);
        }
    }

    lv_obj_scroll_to_view(s_list.rows[selected_index].row, LV_ANIM_ON);
}
