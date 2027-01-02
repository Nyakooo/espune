#ifndef UI_EVENTS_H
#define UI_EVENTS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_EVENT_NONE = 0,
    UI_EVENT_PREV,
    UI_EVENT_NEXT,
    UI_EVENT_ENTER,
    UI_EVENT_BACK,
} ui_event_t;

typedef enum {
    UI_ACTION_TOGGLE_PLAY_PAUSE = 0,
    UI_ACTION_PREV_TRACK,
    UI_ACTION_NEXT_TRACK,
    UI_ACTION_SELECT_TRACK,
    UI_ACTION_VOLUME_UP,
    UI_ACTION_VOLUME_DOWN,
    UI_ACTION_TOGGLE_FAVORITE,
    UI_ACTION_TOGGLE_SPACE3D,
    UI_ACTION_CYCLE_EQ,
    UI_ACTION_CYCLE_PLAY_MODE,
    UI_ACTION_TOGGLE_GAIN,
    UI_ACTION_CYCLE_BRIGHTNESS,
    UI_ACTION_CYCLE_THEME,
    UI_ACTION_CYCLE_SLEEP_TIMER,
} ui_action_type_t;

typedef struct {
    ui_action_type_t type;
    uint16_t track_index;
} ui_action_t;

typedef void (*ui_action_cb_t)(const ui_action_t *action, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* UI_EVENTS_H */
