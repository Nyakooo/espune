#include "ui_theme.h"

uint32_t ui_theme_accent_hex(ui_theme_id_t theme) {
    switch (theme) {
        case UI_THEME_CYAN:    return 0x38BDF8;
        case UI_THEME_EMERALD: return 0x10B981;
        case UI_THEME_CRIMSON: return 0xF43F5E;
        case UI_THEME_AMBER:
        default:               return 0xFF9500;
    }
}

lv_color_t ui_theme_accent(ui_theme_id_t theme) {
    return lv_color_hex(ui_theme_accent_hex(theme));
}

const char *ui_theme_name(ui_theme_id_t theme) {
    switch (theme) {
        case UI_THEME_CYAN:    return "Studio Cyan";
        case UI_THEME_EMERALD: return "Ref Green";
        case UI_THEME_CRIMSON: return "Analog Red";
        case UI_THEME_AMBER:
        default:               return "HiFi Amber";
    }
}

const char *ui_play_mode_short(ui_play_mode_t mode) {
    switch (mode) {
        case UI_PLAY_MODE_LOOP_ALL:   return "ALL";
        case UI_PLAY_MODE_REPEAT_ONE: return "ONE";
        case UI_PLAY_MODE_SHUFFLE:    return "SHF";
        case UI_PLAY_MODE_ORDER:
        default:                      return "SEQ";
    }
}

const char *ui_play_mode_name(ui_play_mode_t mode) {
    switch (mode) {
        case UI_PLAY_MODE_LOOP_ALL:   return "Loop All";
        case UI_PLAY_MODE_REPEAT_ONE: return "Repeat One";
        case UI_PLAY_MODE_SHUFFLE:    return "Shuffle";
        case UI_PLAY_MODE_ORDER:
        default:                      return "Sequential";
    }
}

const char *ui_eq_name(ui_eq_preset_t eq) {
    switch (eq) {
        case UI_EQ_BASS:       return "Bass Boost";
        case UI_EQ_VOCAL:      return "Vocal";
        case UI_EQ_ACOUSTIC:   return "Acoustic";
        case UI_EQ_ELECTRONIC: return "Electronic";
        case UI_EQ_FLAT:
        default:               return "Flat";
    }
}

void ui_eq_bands(ui_eq_preset_t eq, int8_t out_bands[5]) {
    /* 5 bands: 60Hz, 230Hz, 910Hz, 3.6kHz, 14kHz, range 0..100 */
    static const int8_t kCurves[UI_EQ_COUNT][5] = {
        {50, 50, 50, 50, 50}, /* Flat */
        {88, 74, 48, 46, 52}, /* Bass Boost */
        {38, 46, 82, 76, 54}, /* Vocal */
        {62, 58, 52, 68, 76}, /* Acoustic */
        {82, 64, 44, 72, 86}, /* Electronic */
    };
    uint8_t idx = (eq < UI_EQ_COUNT) ? (uint8_t)eq : 0U;
    for (int i = 0; i < 5; ++i) {
        out_bands[i] = kCurves[idx][i];
    }
}
