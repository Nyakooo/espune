#ifndef UI_SCREENS_H
#define UI_SCREENS_H

#include <stdint.h>
#include "lvgl.h"
#include "ui_state.h"

lv_obj_t *screen_home_create(void);
void screen_home_render(const ui_state_t *state, uint8_t selected_tile);

lv_obj_t *screen_player_create(void);
void screen_player_render(const ui_state_t *state);

lv_obj_t *screen_list_create(void);
void screen_list_render(const ui_state_t *state, uint16_t selected_index);

lv_obj_t *screen_dsp_create(void);
void screen_dsp_render(const ui_state_t *state, uint8_t selected_row);

lv_obj_t *screen_settings_create(void);
void screen_settings_render(const ui_state_t *state, uint8_t selected_row);

#endif /* UI_SCREENS_H */
