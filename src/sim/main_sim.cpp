#include <SDL.h>
#include <cmath>
#include <cstdio>
#include <cstdint>

#include "lvgl.h"
#include "ui/ui_events.h"
#include "ui/ui_manager.h"
#include "ui/ui_state.h"

namespace {

constexpr int kWindowScale = 2;
constexpr int kBezelPad = 12;
constexpr int kDeckHeight = 104;
constexpr int kLogicalW = UI_SCREEN_W + kBezelPad * 2;
constexpr int kLogicalH = UI_SCREEN_H + kBezelPad * 2 + kDeckHeight;
constexpr uint32_t kDrawBufLines = 40;

enum class SimButtonId : uint8_t {
    Prev = 0,
    Enter,
    Next,
    Back,
    VolDown,
    VolUp,
};

struct SimButton {
    SimButtonId id;
    SDL_Rect rect;
    bool accent;
};

constexpr int kDeckTop = kBezelPad + UI_SCREEN_H + 12;
constexpr int kBtnGap = 8;
constexpr int kBtnW = (UI_SCREEN_W - kBtnGap * 2) / 3;
constexpr int kBtnH = 42;
constexpr int kRow1Y = kDeckTop;
constexpr int kRow2Y = kDeckTop + kBtnH + 8;

constexpr SimButton kButtons[] = {
    {SimButtonId::Prev,    {kBezelPad,                      kRow1Y, kBtnW, kBtnH}, false},
    {SimButtonId::Enter,   {kBezelPad + (kBtnW + kBtnGap),  kRow1Y, kBtnW, kBtnH}, true},
    {SimButtonId::Next,    {kBezelPad + (kBtnW + kBtnGap)*2,kRow1Y, kBtnW, kBtnH}, false},
    {SimButtonId::Back,    {kBezelPad,                      kRow2Y, kBtnW, kBtnH}, false},
    {SimButtonId::VolDown, {kBezelPad + (kBtnW + kBtnGap),  kRow2Y, kBtnW, kBtnH}, false},
    {SimButtonId::VolUp,   {kBezelPad + (kBtnW + kBtnGap)*2,kRow2Y, kBtnW, kBtnH}, false},
};

struct SdlContext {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *texture = nullptr;
    int hovered_btn = -1;
    int pressed_btn = -1;
    bool deck_dirty = true;
};

SdlContext g_sdl;
uint16_t g_draw_buf[UI_SCREEN_W * kDrawBufLines];

ui_track_info_t g_mock_tracks[] = {
    {"Midnight Echoes (Extended Acoustic Mix)", "Luna Waves",  "Afterglow",     "FLAC", "24/96",   214, 0xFF9500, true},
    {"Neon Skyline",                            "Synth Pulse", "Night Drive",   "FLAC", "24/48",   185, 0x38BDF8, false},
    {"Rain on Glass",                           "Mono Drift",  "Quiet Rooms",   "WAV",  "16/44.1", 242, 0x10B981, true},
    {"Digital Horizon (24-Bit Remaster)",       "Cloud Nine",  "Stratosphere",  "FLAC", "24/192",  198, 0xA855F7, false},
    {"Quiet Orbit",                             "North Star",  "Deep Space",    "MP3",  "320k",    164, 0xF43F5E, false},
    {"Amber Nocturne",                          "Velvet Tape", "Analog Tape",   "FLAC", "24/96",   206, 0xF59E0B, true},
    {"Glass Cathedral",                         "Echo Chamber","Resonance",     "FLAC", "16/44.1", 256, 0x06B6D4, false},
    {"Late Subway Jazz",                        "Blue Trio",   "Live Session",  "WAV",  "24/48",   192, 0xEC4899, false},
};

constexpr uint16_t kMockTrackCount =
    static_cast<uint16_t>(sizeof(g_mock_tracks) / sizeof(g_mock_tracks[0]));

struct MockPlayer {
    ui_state_t state{};
    uint32_t last_sec_ms = 0;
    uint32_t last_spec_ms = 0;
    float phase = 0.0f;

    void init() {
        state.tracks = g_mock_tracks;
        state.track_count = kMockTrackCount;
        state.current_track_index = 0;
        state.position_sec = 38;
        state.duration_sec = g_mock_tracks[0].duration_sec;
        state.volume_pct = 72;
        state.battery_pct = 86;
        state.brightness_pct = 80;
        state.sleep_timer_min = 0;
        state.is_playing = true;
        state.space3d_enabled = true;
        state.high_gain = false;
        state.play_mode = UI_PLAY_MODE_LOOP_ALL;
        state.eq_preset = UI_EQ_FLAT;
        state.theme = UI_THEME_AMBER;
        last_sec_ms = SDL_GetTicks();
        last_spec_ms = last_sec_ms;
    }

    void selectTrack(uint16_t index) {
        if (state.track_count == 0) {
            return;
        }
        state.current_track_index = index % state.track_count;
        state.position_sec = 0;
        state.duration_sec = state.tracks[state.current_track_index].duration_sec;
        state.is_playing = true;
    }

    void prevTrack() {
        if (state.track_count == 0) return;
        uint16_t idx = (state.current_track_index == 0)
                           ? static_cast<uint16_t>(state.track_count - 1U)
                           : static_cast<uint16_t>(state.current_track_index - 1U);
        selectTrack(idx);
    }

    void nextTrack() {
        if (state.track_count == 0) return;
        if (state.play_mode == UI_PLAY_MODE_REPEAT_ONE) {
            selectTrack(state.current_track_index);
            return;
        }
        if (state.play_mode == UI_PLAY_MODE_SHUFFLE) {
            uint16_t idx = static_cast<uint16_t>((state.current_track_index + 3U) % state.track_count);
            selectTrack(idx);
            return;
        }
        selectTrack(static_cast<uint16_t>((state.current_track_index + 1U) % state.track_count));
    }

    void adjustVolume(int delta) {
        int next = static_cast<int>(state.volume_pct) + delta;
        if (next < 0) next = 0;
        if (next > 100) next = 100;
        state.volume_pct = static_cast<uint8_t>(next);
    }

    bool tick(uint32_t now_ms) {
        bool changed = false;

        /* 60ms live spectrum update */
        if ((now_ms - last_spec_ms) >= 60U) {
            last_spec_ms = now_ms;
            if (state.is_playing) {
                phase += 0.28f;
                const float beat = 0.65f + 0.35f * std::sin(phase * 1.4f);
                const float bass_boost = (state.eq_preset == UI_EQ_BASS) ? 1.25f : 1.0f;
                for (int i = 0; i < UI_SPECTRUM_BARS; ++i) {
                    float f = static_cast<float>(i);
                    float wave = 0.5f + 0.5f * std::sin(phase * (1.1f + f * 0.22f) + f * 0.7f);
                    float envelope = (i < 4) ? bass_boost : (1.0f - f * 0.03f);
                    int val = static_cast<int>(18.0f + wave * beat * envelope * 78.0f);
                    if (val < 6) val = 6;
                    if (val > 100) val = 100;
                    state.spectrum[i] = static_cast<uint8_t>(val);
                }
                changed = true;
            } else {
                for (int i = 0; i < UI_SPECTRUM_BARS; ++i) {
                    if (state.spectrum[i] > 4U) {
                        state.spectrum[i] = static_cast<uint8_t>((state.spectrum[i] * 7U) / 10U);
                        changed = true;
                    }
                }
            }
        }

        /* 1000ms playback clock */
        if (!state.is_playing) {
            last_sec_ms = now_ms;
        } else if ((now_ms - last_sec_ms) >= 1000U) {
            last_sec_ms += 1000U;
            if (state.position_sec + 1U >= state.duration_sec) {
                nextTrack();
            } else {
                state.position_sec += 1U;
            }
            changed = true;
        }

        return changed;
    }
};

void draw_filled_triangle_left(SDL_Renderer *r, int cx, int cy, int half_h, int width) {
    for (int dx = 0; dx < width; ++dx) {
        int span = (half_h * dx) / width;
        SDL_RenderDrawLine(r, cx - width / 2 + dx, cy - span, cx - width / 2 + dx, cy + span);
    }
}

void draw_filled_triangle_right(SDL_Renderer *r, int cx, int cy, int half_h, int width) {
    for (int dx = 0; dx < width; ++dx) {
        int span = (half_h * (width - 1 - dx)) / width;
        SDL_RenderDrawLine(r, cx - width / 2 + dx, cy - span, cx - width / 2 + dx, cy + span);
    }
}

void draw_button_icon(SDL_Renderer *r, const SimButton &btn) {
    const int cx = btn.rect.x + btn.rect.w / 2;
    const int cy = btn.rect.y + btn.rect.h / 2;

    if (btn.accent) {
        SDL_SetRenderDrawColor(r, 0x0D, 0x0E, 0x12, 0xFF);
    } else {
        SDL_SetRenderDrawColor(r, 0xF8, 0xFA, 0xFC, 0xFF);
    }

    switch (btn.id) {
        case SimButtonId::Prev: {
            SDL_Rect bar{cx - 8, cy - 6, 2, 13};
            SDL_RenderFillRect(r, &bar);
            draw_filled_triangle_left(r, cx + 2, cy, 6, 9);
            break;
        }
        case SimButtonId::Next: {
            draw_filled_triangle_right(r, cx - 2, cy, 6, 9);
            SDL_Rect bar{cx + 6, cy - 6, 2, 13};
            SDL_RenderFillRect(r, &bar);
            break;
        }
        case SimButtonId::Enter: {
            draw_filled_triangle_right(r, cx - 5, cy, 6, 8);
            SDL_Rect p1{cx + 2, cy - 6, 3, 13};
            SDL_Rect p2{cx + 7, cy - 6, 3, 13};
            SDL_RenderFillRect(r, &p1);
            SDL_RenderFillRect(r, &p2);
            break;
        }
        case SimButtonId::Back: {
            SDL_Rect l1{cx - 8, cy - 6, 16, 2};
            SDL_Rect l2{cx - 8, cy - 1, 16, 2};
            SDL_Rect l3{cx - 8, cy + 4, 16, 2};
            SDL_RenderFillRect(r, &l1);
            SDL_RenderFillRect(r, &l2);
            SDL_RenderFillRect(r, &l3);
            break;
        }
        case SimButtonId::VolDown: {
            SDL_Rect minus{cx - 6, cy - 1, 13, 3};
            SDL_RenderFillRect(r, &minus);
            break;
        }
        case SimButtonId::VolUp: {
            SDL_Rect h{cx - 6, cy - 1, 13, 3};
            SDL_Rect v{cx - 1, cy - 6, 3, 13};
            SDL_RenderFillRect(r, &h);
            SDL_RenderFillRect(r, &v);
            break;
        }
    }
}

void present_frame() {
    SDL_Renderer *r = g_sdl.renderer;

    SDL_SetRenderDrawColor(r, 0x07, 0x08, 0x0B, 0xFF);
    SDL_RenderClear(r);

    SDL_Rect bezel{kBezelPad - 1, kBezelPad - 1, UI_SCREEN_W + 2, UI_SCREEN_H + 2};
    SDL_SetRenderDrawColor(r, 0x26, 0x2A, 0x36, 0xFF);
    SDL_RenderDrawRect(r, &bezel);

    SDL_Rect lcd_rect{kBezelPad, kBezelPad, UI_SCREEN_W, UI_SCREEN_H};
    SDL_RenderCopy(r, g_sdl.texture, nullptr, &lcd_rect);

    constexpr int btn_count = static_cast<int>(sizeof(kButtons) / sizeof(kButtons[0]));
    for (int i = 0; i < btn_count; ++i) {
        const SimButton &btn = kButtons[i];
        const bool is_hovered = (i == g_sdl.hovered_btn);
        const bool is_pressed = (i == g_sdl.pressed_btn);

        if (btn.accent) {
            if (is_pressed)      SDL_SetRenderDrawColor(r, 0xCC, 0x77, 0x00, 0xFF);
            else if (is_hovered) SDL_SetRenderDrawColor(r, 0xFF, 0xAA, 0x33, 0xFF);
            else                 SDL_SetRenderDrawColor(r, 0xFF, 0x95, 0x00, 0xFF);
        } else {
            if (is_pressed)      SDL_SetRenderDrawColor(r, 0x2D, 0x33, 0x42, 0xFF);
            else if (is_hovered) SDL_SetRenderDrawColor(r, 0x24, 0x29, 0x36, 0xFF);
            else                 SDL_SetRenderDrawColor(r, 0x1B, 0x1E, 0x26, 0xFF);
        }
        SDL_RenderFillRect(r, &btn.rect);

        if (!btn.accent) {
            SDL_SetRenderDrawColor(r, 0x2C, 0x31, 0x3F, 0xFF);
            SDL_RenderDrawRect(r, &btn.rect);
        }
        draw_button_icon(r, btn);
    }

    SDL_RenderPresent(r);
    g_sdl.deck_dirty = false;
}

int hit_test_button(int x, int y) {
    constexpr int btn_count = static_cast<int>(sizeof(kButtons) / sizeof(kButtons[0]));
    for (int i = 0; i < btn_count; ++i) {
        const SDL_Rect &rc = kButtons[i].rect;
        if (x >= rc.x && x < (rc.x + rc.w) && y >= rc.y && y < (rc.y + rc.h)) {
            return i;
        }
    }
    return -1;
}

void trigger_button(SimButtonId id, MockPlayer &player) {
    switch (id) {
        case SimButtonId::Prev:
            ui_manager_handle_event(UI_EVENT_PREV);
            break;
        case SimButtonId::Next:
            ui_manager_handle_event(UI_EVENT_NEXT);
            break;
        case SimButtonId::Enter:
            ui_manager_handle_event(UI_EVENT_ENTER);
            break;
        case SimButtonId::Back:
            ui_manager_handle_event(UI_EVENT_BACK);
            break;
        case SimButtonId::VolDown:
            player.adjustVolume(-5);
            ui_manager_update_state(&player.state);
            ui_manager_show_volume_osd(player.state.volume_pct);
            break;
        case SimButtonId::VolUp:
            player.adjustVolume(5);
            ui_manager_update_state(&player.state);
            ui_manager_show_volume_osd(player.state.volume_pct);
            break;
    }
}

uint32_t sdl_tick_cb() {
    return SDL_GetTicks();
}

void sdl_flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map) {
    const int w = area->x2 - area->x1 + 1;
    const int h = area->y2 - area->y1 + 1;

    SDL_Rect rect{area->x1, area->y1, w, h};
    SDL_UpdateTexture(g_sdl.texture, &rect, px_map, w * static_cast<int>(sizeof(uint16_t)));

    if (lv_display_flush_is_last(disp)) {
        present_frame();
    }

    lv_display_flush_ready(disp);
}

void on_ui_action(const ui_action_t *action, void *user_data) {
    auto *player = static_cast<MockPlayer *>(user_data);
    if (player == nullptr || action == nullptr) {
        return;
    }

    switch (action->type) {
        case UI_ACTION_TOGGLE_PLAY_PAUSE:
            player->state.is_playing = !player->state.is_playing;
            break;
        case UI_ACTION_PREV_TRACK:
            player->prevTrack();
            break;
        case UI_ACTION_NEXT_TRACK:
            player->nextTrack();
            break;
        case UI_ACTION_SELECT_TRACK:
            player->selectTrack(action->track_index);
            break;
        case UI_ACTION_VOLUME_UP:
            player->adjustVolume(5);
            ui_manager_update_state(&player->state);
            ui_manager_show_volume_osd(player->state.volume_pct);
            return;
        case UI_ACTION_VOLUME_DOWN:
            player->adjustVolume(-5);
            ui_manager_update_state(&player->state);
            ui_manager_show_volume_osd(player->state.volume_pct);
            return;
        case UI_ACTION_TOGGLE_FAVORITE:
            if (action->track_index < kMockTrackCount) {
                g_mock_tracks[action->track_index].is_favorite =
                    !g_mock_tracks[action->track_index].is_favorite;
            }
            break;
        case UI_ACTION_TOGGLE_SPACE3D:
            player->state.space3d_enabled = !player->state.space3d_enabled;
            break;
        case UI_ACTION_CYCLE_EQ:
            player->state.eq_preset =
                static_cast<ui_eq_preset_t>((player->state.eq_preset + 1U) % UI_EQ_COUNT);
            break;
        case UI_ACTION_CYCLE_PLAY_MODE:
            player->state.play_mode =
                static_cast<ui_play_mode_t>((player->state.play_mode + 1U) % UI_PLAY_MODE_COUNT);
            break;
        case UI_ACTION_TOGGLE_GAIN:
            player->state.high_gain = !player->state.high_gain;
            break;
        case UI_ACTION_CYCLE_BRIGHTNESS:
            player->state.brightness_pct =
                (player->state.brightness_pct >= 100U)
                    ? 20U
                    : static_cast<uint8_t>(player->state.brightness_pct + 20U);
            break;
        case UI_ACTION_CYCLE_THEME:
            player->state.theme =
                static_cast<ui_theme_id_t>((player->state.theme + 1U) % UI_THEME_COUNT);
            break;
        case UI_ACTION_CYCLE_SLEEP_TIMER:
            if (player->state.sleep_timer_min == 0)       player->state.sleep_timer_min = 15;
            else if (player->state.sleep_timer_min == 15) player->state.sleep_timer_min = 30;
            else if (player->state.sleep_timer_min == 30) player->state.sleep_timer_min = 60;
            else                                          player->state.sleep_timer_min = 0;
            break;
    }
    ui_manager_update_state(&player->state);
}

ui_event_t map_key_to_ui_event(SDL_Keycode key) {
    switch (key) {
        case SDLK_UP:
        case SDLK_LEFT:
            return UI_EVENT_PREV;
        case SDLK_DOWN:
        case SDLK_RIGHT:
            return UI_EVENT_NEXT;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            return UI_EVENT_ENTER;
        case SDLK_ESCAPE:
        case SDLK_BACKSPACE:
            return UI_EVENT_BACK;
        default:
            return UI_EVENT_NONE;
    }
}

void print_controls() {
    std::printf("Espune HiFi DAP Simulator (%dx%d | 5-Screen Product UI)\n", UI_SCREEN_W, UI_SCREEN_H);
    std::printf("Virtual Buttons:\n");
    std::printf("  Row 1 : [|< Prev]  [Play/OK]    [>| Next]\n");
    std::printf("  Row 2 : [= Menu]   [- Vol-]     [+ Vol+]\n");
    std::fflush(stdout);
}

}  // namespace

int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    g_sdl.window = SDL_CreateWindow(
        "Espune HiFi DAP Simulator",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        kLogicalW * kWindowScale,
        kLogicalH * kWindowScale,
        SDL_WINDOW_SHOWN);
    if (g_sdl.window == nullptr) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    g_sdl.renderer = SDL_CreateRenderer(
        g_sdl.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (g_sdl.renderer == nullptr) {
        g_sdl.renderer = SDL_CreateRenderer(g_sdl.window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (g_sdl.renderer == nullptr) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(g_sdl.window);
        SDL_Quit();
        return 1;
    }

    SDL_RenderSetLogicalSize(g_sdl.renderer, kLogicalW, kLogicalH);
    g_sdl.texture = SDL_CreateTexture(
        g_sdl.renderer,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        UI_SCREEN_W,
        UI_SCREEN_H);
    if (g_sdl.texture == nullptr) {
        std::fprintf(stderr, "SDL_CreateTexture failed: %s\n", SDL_GetError());
        SDL_DestroyRenderer(g_sdl.renderer);
        SDL_DestroyWindow(g_sdl.window);
        SDL_Quit();
        return 1;
    }

    lv_init();
    lv_tick_set_cb(sdl_tick_cb);

    lv_display_t *disp = lv_display_create(UI_SCREEN_W, UI_SCREEN_H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, g_draw_buf, nullptr, sizeof(g_draw_buf),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, sdl_flush_cb);

    MockPlayer player;
    player.init();

    ui_manager_set_action_cb(on_ui_action, &player);
    ui_manager_init(&player.state);
    print_controls();

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
                break;
            }
            if (ev.type == SDL_MOUSEMOTION) {
                int hit = hit_test_button(ev.motion.x, ev.motion.y);
                if (hit != g_sdl.hovered_btn) {
                    g_sdl.hovered_btn = hit;
                    g_sdl.deck_dirty = true;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int hit = hit_test_button(ev.button.x, ev.button.y);
                if (hit >= 0) {
                    g_sdl.pressed_btn = hit;
                    g_sdl.deck_dirty = true;
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                int hit = hit_test_button(ev.button.x, ev.button.y);
                if (g_sdl.pressed_btn >= 0 && hit == g_sdl.pressed_btn) {
                    trigger_button(kButtons[hit].id, player);
                }
                if (g_sdl.pressed_btn != -1) {
                    g_sdl.pressed_btn = -1;
                    g_sdl.deck_dirty = true;
                }
            } else if (ev.type == SDL_MOUSEWHEEL) {
                if (ev.wheel.y > 0) {
                    ui_manager_handle_event(UI_EVENT_NEXT);
                } else if (ev.wheel.y < 0) {
                    ui_manager_handle_event(UI_EVENT_PREV);
                }
            } else if (ev.type == SDL_KEYDOWN) {
                const SDL_Keycode key = ev.key.keysym.sym;
                if (key == SDLK_q) {
                    running = false;
                    break;
                }
                if (key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS) {
                    player.adjustVolume(5);
                    ui_manager_update_state(&player.state);
                    ui_manager_show_volume_osd(player.state.volume_pct);
                    continue;
                }
                if (key == SDLK_MINUS || key == SDLK_KP_MINUS) {
                    player.adjustVolume(-5);
                    ui_manager_update_state(&player.state);
                    ui_manager_show_volume_osd(player.state.volume_pct);
                    continue;
                }
                const ui_event_t ui_ev = map_key_to_ui_event(key);
                if (ui_ev != UI_EVENT_NONE) {
                    ui_manager_handle_event(ui_ev);
                }
            }
        }

        if (player.tick(SDL_GetTicks())) {
            ui_manager_update_state(&player.state);
        }

        lv_timer_handler();
        if (g_sdl.deck_dirty) {
            present_frame();
        }
        SDL_Delay(5);
    }

    SDL_DestroyTexture(g_sdl.texture);
    SDL_DestroyRenderer(g_sdl.renderer);
    SDL_DestroyWindow(g_sdl.window);
    SDL_Quit();
    return 0;
}
