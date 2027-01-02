#ifndef UI_STATE_H
#define UI_STATE_H

#include <stdbool.h>
#include <stdint.h>

#ifndef UI_SCREEN_W
#define UI_SCREEN_W 240
#endif

#ifndef UI_SCREEN_H
#define UI_SCREEN_H 320
#endif

#define UI_SPECTRUM_BARS 12
#define UI_MAX_TRACKS    32

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_PLAY_MODE_ORDER = 0,
    UI_PLAY_MODE_LOOP_ALL,
    UI_PLAY_MODE_REPEAT_ONE,
    UI_PLAY_MODE_SHUFFLE,
    UI_PLAY_MODE_COUNT
} ui_play_mode_t;

typedef enum {
    UI_EQ_FLAT = 0,
    UI_EQ_BASS,
    UI_EQ_VOCAL,
    UI_EQ_ACOUSTIC,
    UI_EQ_ELECTRONIC,
    UI_EQ_COUNT
} ui_eq_preset_t;

typedef enum {
    UI_THEME_AMBER = 0,   /* #FF9500 HiFi Amber */
    UI_THEME_CYAN,        /* #38BDF8 Studio Cyan */
    UI_THEME_EMERALD,     /* #10B981 Reference Green */
    UI_THEME_CRIMSON,     /* #F43F5E Analog Red */
    UI_THEME_COUNT
} ui_theme_id_t;

typedef struct {
    const char *title;
    const char *artist;
    const char *album;
    const char *format;     /* e.g. "FLAC", "WAV", "MP3" */
    const char *spec;       /* e.g. "24bit/96kHz", "320kbps" */
    uint32_t duration_sec;
    uint32_t cover_color;   /* Accent tint for album art card */
    bool is_favorite;
} ui_track_info_t;

typedef struct {
    const ui_track_info_t *tracks;
    uint16_t track_count;
    uint16_t current_track_index;
    uint32_t position_sec;
    uint32_t duration_sec;
    uint8_t volume_pct;       /* 0..100 */
    uint8_t battery_pct;      /* 0..100 */
    uint8_t brightness_pct;   /* 20..100 */
    uint16_t sleep_timer_min; /* 0 = Off, 15, 30, 60 */
    bool is_playing;
    bool space3d_enabled;
    bool high_gain;
    ui_play_mode_t play_mode;
    ui_eq_preset_t eq_preset;
    ui_theme_id_t theme;
    uint8_t spectrum[UI_SPECTRUM_BARS]; /* 0..100 live spectrum levels */
} ui_state_t;

#ifdef __cplusplus
}
#endif

#endif /* UI_STATE_H */
