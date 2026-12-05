/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "chordlist_viewer.h"
#include "lvgl.h"

#include <array>
#include <vector>

#if USE_DESKTOP
struct SDL_Renderer;
struct SDL_Texture;
struct SDL_Window;
#endif

namespace app {

class AssetManager;

class HdmiPresenter {
public:
    explicit HdmiPresenter(AssetManager& assets
#if USE_DESKTOP
                           , SDL_Window* reference_window = nullptr
#endif
                           );
    ~HdmiPresenter();

    HdmiPresenter(const HdmiPresenter&) = delete;
    HdmiPresenter& operator=(const HdmiPresenter&) = delete;

    void update(const SongPresentationState& state);
    void toggle_light_mode();
    bool active() const;
    void desktop_window_exposed();

private:
    bool initialize();
    bool initialize_layout();
    void render(const SongPresentationState& state);
    void invalidate();
    static void hotplug_timer_cb(lv_timer_t* timer);
#if USE_DESKTOP
    bool initialize_desktop_display(SDL_Window* reference_window);
    static void desktop_flush_cb(lv_display_t* display, const lv_area_t* area, uint8_t* px_map);
    void present_desktop_frame();
#endif

    AssetManager& assets_;
    lv_display_t* display_{nullptr};
    lv_timer_t* hotplug_timer_{nullptr};
    lv_obj_t* screen_{nullptr};
    lv_obj_t* title_label_{nullptr};
    lv_obj_t* artist_label_{nullptr};
    lv_obj_t* chords_label_{nullptr};
    lv_obj_t* rule_{nullptr};
    lv_obj_t* footer_label_{nullptr};
    std::array<lv_obj_t*, 9> lyric_labels_{};
    const lv_font_t* title_font_{nullptr};
    const lv_font_t* meta_font_{nullptr};
    const lv_font_t* lyric_font_{nullptr};
    int32_t width_{0};
    int32_t height_{0};
    float scale_{1.0F};
    bool light_mode_{false};
    SongPresentationState last_state_;
#if USE_DESKTOP
    SDL_Window* desktop_window_{nullptr};
    SDL_Renderer* desktop_renderer_{nullptr};
    SDL_Texture* desktop_texture_{nullptr};
    std::vector<uint32_t> desktop_framebuffer_;
    bool desktop_capture_pending_{false};
#endif
};

} // namespace app
