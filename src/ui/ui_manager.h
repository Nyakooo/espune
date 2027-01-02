#ifndef UI_MANAGER_H
#define UI_MANAGER_H

#include "ui_events.h"
#include "ui_state.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_SCREEN_HOME = 0,
    UI_SCREEN_PLAYER,
    UI_SCREEN_LIST,
    UI_SCREEN_DSP,
    UI_SCREEN_SETTINGS,
} ui_screen_id_t;

void ui_manager_init(const ui_state_t *initial_state);
void ui_manager_set_action_cb(ui_action_cb_t cb, void *user_data);
void ui_manager_update_state(const ui_state_t *state);
void ui_manager_handle_event(ui_event_t event);
void ui_manager_show_volume_osd(uint8_t volume_pct);
ui_screen_id_t ui_manager_current_screen(void);

#ifdef __cplusplus
}
#endif

#endif /* UI_MANAGER_H */
