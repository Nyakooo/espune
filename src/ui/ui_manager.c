#include "ui_manager.h"

#include <stddef.h>
#include "lvgl.h"
#include "ui_screens.h"
#include "ui_theme.h"

#define HOME_TILE_COUNT    4
#define DSP_ROW_COUNT      5
#define SETTINGS_ROW_COUNT 4
#define VOL_OSD_TIMEOUT_MS 1400

typedef struct {
    lv_obj_t *home_scr;
    lv_obj_t *player_scr;
    lv_obj_t *list_scr;
    lv_obj_t *dsp_scr;
    lv_obj_t *settings_scr;

    /* Global floating Volume OSD on lv_layer_top() */
    lv_obj_t *vol_osd;
    lv_obj_t *vol_osd_bar;
    lv_obj_t *vol_osd_lbl;
    lv_timer_t *vol_osd_timer;

    ui_screen_id_t active_screen;
    ui_state_t state;
    uint8_t home_cursor;
    uint16_t list_cursor;
    uint8_t dsp_cursor;
    uint8_t settings_cursor;

    ui_action_cb_t action_cb;
    void *action_user_data;
    bool initialized;
} ui_manager_ctx_t;

static ui_manager_ctx_t s_ctx;

static void emit_action(ui_action_type_t type, uint16_t track_index) {
    if (s_ctx.action_cb == NULL) {
        return;
    }
    ui_action_t action;
    action.type = type;
    action.track_index = track_index;
    s_ctx.action_cb(&action, s_ctx.action_user_data);
}

static void vol_osd_hide_cb(lv_timer_t *timer) {
    (void)timer;
    if (s_ctx.vol_osd != NULL) {
        lv_obj_set_hidden(s_ctx.vol_osd, true);
    }
    if (s_ctx.vol_osd_timer != NULL) {
        lv_timer_pause(s_ctx.vol_osd_timer);
    }
}

static void create_volume_osd(void) {
    lv_obj_t *osd = lv_obj_create(lv_layer_top());
    lv_obj_set_size(osd, 176, 52);
    lv_obj_set_scrollable(osd, false);
    lv_obj_set_style_radius(osd, 12, 0);
    lv_obj_set_style_bg_color(osd, lv_color_hex(UI_COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(osd, LV_OPA_90, 0);
    lv_obj_set_style_border_width(osd, 1, 0);
    lv_obj_set_style_border_color(osd, lv_color_hex(0xFF9500), 0);
    lv_obj_set_style_pad_hor(osd, 14, 0);
    lv_obj_set_style_pad_ver(osd, 8, 0);
    lv_obj_set_style_pad_row(osd, 6, 0);
    lv_obj_set_flex_flow(osd, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(osd, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(osd, LV_ALIGN_TOP_MID, 0, 44);
    lv_obj_set_hidden(osd, true);

    s_ctx.vol_osd_lbl = lv_label_create(osd);
    lv_obj_set_style_text_font(s_ctx.vol_osd_lbl, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(s_ctx.vol_osd_lbl, lv_color_hex(UI_COLOR_TEXT_MAIN), 0);
    lv_label_set_text(s_ctx.vol_osd_lbl, LV_SYMBOL_VOLUME_MAX "  VOL 65%");

    s_ctx.vol_osd_bar = lv_bar_create(osd);
    lv_obj_set_size(s_ctx.vol_osd_bar, lv_pct(100), 6);
    lv_bar_set_range(s_ctx.vol_osd_bar, 0, 100);
    lv_obj_set_style_bg_color(s_ctx.vol_osd_bar, lv_color_hex(UI_COLOR_BG), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_ctx.vol_osd_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ctx.vol_osd_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_radius(s_ctx.vol_osd_bar, 3, LV_PART_INDICATOR);

    s_ctx.vol_osd = osd;
    s_ctx.vol_osd_timer = lv_timer_create(vol_osd_hide_cb, VOL_OSD_TIMEOUT_MS, NULL);
    lv_timer_pause(s_ctx.vol_osd_timer);
}

static lv_obj_t *screen_obj_for(ui_screen_id_t id) {
    switch (id) {
        case UI_SCREEN_HOME:     return s_ctx.home_scr;
        case UI_SCREEN_LIST:     return s_ctx.list_scr;
        case UI_SCREEN_DSP:      return s_ctx.dsp_scr;
        case UI_SCREEN_SETTINGS: return s_ctx.settings_scr;
        case UI_SCREEN_PLAYER:
        default:                 return s_ctx.player_scr;
    }
}

static void render_active_screen(void) {
    switch (s_ctx.active_screen) {
        case UI_SCREEN_HOME:
            screen_home_render(&s_ctx.state, s_ctx.home_cursor);
            break;
        case UI_SCREEN_PLAYER:
            screen_player_render(&s_ctx.state);
            break;
        case UI_SCREEN_LIST:
            screen_list_render(&s_ctx.state, s_ctx.list_cursor);
            break;
        case UI_SCREEN_DSP:
            screen_dsp_render(&s_ctx.state, s_ctx.dsp_cursor);
            break;
        case UI_SCREEN_SETTINGS:
            screen_settings_render(&s_ctx.state, s_ctx.settings_cursor);
            break;
    }
}

static void switch_to_screen(ui_screen_id_t target) {
    if (target == s_ctx.active_screen) {
        return;
    }
    s_ctx.active_screen = target;
    if (target == UI_SCREEN_LIST && s_ctx.state.track_count > 0 &&
        s_ctx.state.current_track_index < s_ctx.state.track_count) {
        s_ctx.list_cursor = s_ctx.state.current_track_index;
    }
    render_active_screen();
    lv_screen_load_anim(screen_obj_for(target), LV_SCR_LOAD_ANIM_FADE_IN, 150, 0, false);
}

void ui_manager_init(const ui_state_t *initial_state) {
    s_ctx.home_scr     = screen_home_create();
    s_ctx.player_scr   = screen_player_create();
    s_ctx.list_scr     = screen_list_create();
    s_ctx.dsp_scr      = screen_dsp_create();
    s_ctx.settings_scr = screen_settings_create();
    create_volume_osd();

    s_ctx.active_screen   = UI_SCREEN_PLAYER;
    s_ctx.home_cursor     = 0;
    s_ctx.list_cursor     = 0;
    s_ctx.dsp_cursor      = 0;
    s_ctx.settings_cursor = 0;
    s_ctx.initialized     = true;

    if (initial_state != NULL) {
        s_ctx.state = *initial_state;
        if (s_ctx.state.track_count > 0 &&
            s_ctx.state.current_track_index < s_ctx.state.track_count) {
            s_ctx.list_cursor = s_ctx.state.current_track_index;
        }
    }

    lv_screen_load(s_ctx.player_scr);
    screen_home_render(&s_ctx.state, s_ctx.home_cursor);
    screen_player_render(&s_ctx.state);
    screen_list_render(&s_ctx.state, s_ctx.list_cursor);
    screen_dsp_render(&s_ctx.state, s_ctx.dsp_cursor);
    screen_settings_render(&s_ctx.state, s_ctx.settings_cursor);
}

void ui_manager_set_action_cb(ui_action_cb_t cb, void *user_data) {
    s_ctx.action_cb = cb;
    s_ctx.action_user_data = user_data;
}

void ui_manager_update_state(const ui_state_t *state) {
    if (!s_ctx.initialized || state == NULL) {
        return;
    }
    s_ctx.state = *state;
    if (s_ctx.state.track_count == 0) {
        s_ctx.list_cursor = 0;
    } else if (s_ctx.list_cursor >= s_ctx.state.track_count) {
        s_ctx.list_cursor = (uint16_t)(s_ctx.state.track_count - 1U);
    }
    render_active_screen();
}

void ui_manager_show_volume_osd(uint8_t volume_pct) {
    if (!s_ctx.initialized || s_ctx.vol_osd == NULL) {
        return;
    }
    if (volume_pct > 100U) {
        volume_pct = 100U;
    }
    lv_color_t accent = ui_theme_accent(s_ctx.state.theme);
    lv_obj_set_style_border_color(s_ctx.vol_osd, accent, 0);
    lv_obj_set_style_bg_color(s_ctx.vol_osd_bar, accent, LV_PART_INDICATOR);

    const char *icon = (volume_pct == 0) ? LV_SYMBOL_MUTE
                                         : (volume_pct < 50 ? LV_SYMBOL_VOLUME_MID : LV_SYMBOL_VOLUME_MAX);
    lv_label_set_text_fmt(s_ctx.vol_osd_lbl, "%s  VOL %u%%", icon, (unsigned)volume_pct);
    lv_bar_set_value(s_ctx.vol_osd_bar, (int32_t)volume_pct, LV_ANIM_OFF);
    lv_obj_set_hidden(s_ctx.vol_osd, false);

    if (s_ctx.vol_osd_timer != NULL) {
        lv_timer_reset(s_ctx.vol_osd_timer);
        lv_timer_resume(s_ctx.vol_osd_timer);
    }
}

static void handle_home_event(ui_event_t event) {
    switch (event) {
        case UI_EVENT_PREV:
            s_ctx.home_cursor = (s_ctx.home_cursor == 0)
                                    ? (uint8_t)(HOME_TILE_COUNT - 1U)
                                    : (uint8_t)(s_ctx.home_cursor - 1U);
            screen_home_render(&s_ctx.state, s_ctx.home_cursor);
            break;
        case UI_EVENT_NEXT:
            s_ctx.home_cursor = (uint8_t)((s_ctx.home_cursor + 1U) % HOME_TILE_COUNT);
            screen_home_render(&s_ctx.state, s_ctx.home_cursor);
            break;
        case UI_EVENT_ENTER:
            if (s_ctx.home_cursor == 0)      switch_to_screen(UI_SCREEN_PLAYER);
            else if (s_ctx.home_cursor == 1) switch_to_screen(UI_SCREEN_LIST);
            else if (s_ctx.home_cursor == 2) switch_to_screen(UI_SCREEN_DSP);
            else                             switch_to_screen(UI_SCREEN_SETTINGS);
            break;
        case UI_EVENT_BACK:
            switch_to_screen(UI_SCREEN_PLAYER);
            break;
        default:
            break;
    }
}

static void handle_player_event(ui_event_t event) {
    switch (event) {
        case UI_EVENT_ENTER:
            emit_action(UI_ACTION_TOGGLE_PLAY_PAUSE, s_ctx.state.current_track_index);
            break;
        case UI_EVENT_PREV:
            emit_action(UI_ACTION_VOLUME_DOWN, s_ctx.state.current_track_index);
            break;
        case UI_EVENT_NEXT:
            emit_action(UI_ACTION_VOLUME_UP, s_ctx.state.current_track_index);
            break;
        case UI_EVENT_BACK:
            switch_to_screen(UI_SCREEN_HOME);
            break;
        default:
            break;
    }
}

static void handle_list_event(ui_event_t event) {
    switch (event) {
        case UI_EVENT_PREV:
            if (s_ctx.state.track_count > 0) {
                s_ctx.list_cursor = (s_ctx.list_cursor == 0)
                                        ? (uint16_t)(s_ctx.state.track_count - 1U)
                                        : (uint16_t)(s_ctx.list_cursor - 1U);
                screen_list_render(&s_ctx.state, s_ctx.list_cursor);
            }
            break;
        case UI_EVENT_NEXT:
            if (s_ctx.state.track_count > 0) {
                s_ctx.list_cursor = (uint16_t)((s_ctx.list_cursor + 1U) % s_ctx.state.track_count);
                screen_list_render(&s_ctx.state, s_ctx.list_cursor);
            }
            break;
        case UI_EVENT_ENTER:
            if (s_ctx.state.track_count > 0) {
                emit_action(UI_ACTION_SELECT_TRACK, s_ctx.list_cursor);
            }
            switch_to_screen(UI_SCREEN_PLAYER);
            break;
        case UI_EVENT_BACK:
            switch_to_screen(UI_SCREEN_HOME);
            break;
        default:
            break;
    }
}

static void handle_dsp_event(ui_event_t event) {
    switch (event) {
        case UI_EVENT_PREV:
            s_ctx.dsp_cursor = (s_ctx.dsp_cursor == 0)
                                   ? (uint8_t)(DSP_ROW_COUNT - 1U)
                                   : (uint8_t)(s_ctx.dsp_cursor - 1U);
            screen_dsp_render(&s_ctx.state, s_ctx.dsp_cursor);
            break;
        case UI_EVENT_NEXT:
            s_ctx.dsp_cursor = (uint8_t)((s_ctx.dsp_cursor + 1U) % DSP_ROW_COUNT);
            screen_dsp_render(&s_ctx.state, s_ctx.dsp_cursor);
            break;
        case UI_EVENT_ENTER:
            if (s_ctx.dsp_cursor == 0)      emit_action(UI_ACTION_TOGGLE_SPACE3D, 0);
            else if (s_ctx.dsp_cursor == 1) emit_action(UI_ACTION_CYCLE_EQ, 0);
            else if (s_ctx.dsp_cursor == 2) emit_action(UI_ACTION_CYCLE_PLAY_MODE, 0);
            else if (s_ctx.dsp_cursor == 3) emit_action(UI_ACTION_TOGGLE_GAIN, 0);
            else                            emit_action(UI_ACTION_TOGGLE_FAVORITE, s_ctx.state.current_track_index);
            break;
        case UI_EVENT_BACK:
            switch_to_screen(UI_SCREEN_HOME);
            break;
        default:
            break;
    }
}

static void handle_settings_event(ui_event_t event) {
    switch (event) {
        case UI_EVENT_PREV:
            s_ctx.settings_cursor = (s_ctx.settings_cursor == 0)
                                        ? (uint8_t)(SETTINGS_ROW_COUNT - 1U)
                                        : (uint8_t)(s_ctx.settings_cursor - 1U);
            screen_settings_render(&s_ctx.state, s_ctx.settings_cursor);
            break;
        case UI_EVENT_NEXT:
            s_ctx.settings_cursor = (uint8_t)((s_ctx.settings_cursor + 1U) % SETTINGS_ROW_COUNT);
            screen_settings_render(&s_ctx.state, s_ctx.settings_cursor);
            break;
        case UI_EVENT_ENTER:
            if (s_ctx.settings_cursor == 0)      emit_action(UI_ACTION_CYCLE_THEME, 0);
            else if (s_ctx.settings_cursor == 1) emit_action(UI_ACTION_CYCLE_BRIGHTNESS, 0);
            else if (s_ctx.settings_cursor == 2) emit_action(UI_ACTION_CYCLE_SLEEP_TIMER, 0);
            else                                 emit_action(UI_ACTION_TOGGLE_SPACE3D, 0);
            break;
        case UI_EVENT_BACK:
            switch_to_screen(UI_SCREEN_HOME);
            break;
        default:
            break;
    }
}

void ui_manager_handle_event(ui_event_t event) {
    if (!s_ctx.initialized || event == UI_EVENT_NONE) {
        return;
    }

    switch (s_ctx.active_screen) {
        case UI_SCREEN_HOME:     handle_home_event(event); break;
        case UI_SCREEN_PLAYER:   handle_player_event(event); break;
        case UI_SCREEN_LIST:     handle_list_event(event); break;
        case UI_SCREEN_DSP:      handle_dsp_event(event); break;
        case UI_SCREEN_SETTINGS: handle_settings_event(event); break;
    }
}

ui_screen_id_t ui_manager_current_screen(void) {
    return s_ctx.active_screen;
}
