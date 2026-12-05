/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "hdmi_presenter.h"

#include "asset_manager.h"
#include "logger.h"
#include "hdmi_service.h"
#include "song_format.hpp"

#if USE_DESKTOP
#include "src/debugging/sysmon/lv_sysmon.h"
#endif

#ifndef USE_DESKTOP
#define USE_DESKTOP 0
#endif

#ifndef APP_ENABLE_HDMI_PRESENTER
#define APP_ENABLE_HDMI_PRESENTER 0
#endif

#ifndef APP_ENABLE_HDMI_SIMULATOR
#define APP_ENABLE_HDMI_SIMULATOR 0
#endif

#if APP_ENABLE_HDMI_PRESENTER && !USE_DESKTOP
#include "src/drivers/display/drm/lv_linux_drm.h"
#endif

#if APP_ENABLE_HDMI_SIMULATOR && USE_DESKTOP
#include <SDL.h>
#include <png.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace app {
namespace {

constexpr uint32_t kBackground = 0x101820;
constexpr uint32_t kText = 0xE7EDF2;
constexpr uint32_t kMuted = 0x9FB3C8;
constexpr uint32_t kAccent = 0xF4C95D;
constexpr uint32_t kLightBackground = 0xFFFFFF;
constexpr uint32_t kLightText = 0x18212B;
constexpr uint32_t kLightMuted = 0x526273;
constexpr uint32_t kLightAccent = 0x8A5A00;

lv_obj_t* create_label(lv_obj_t* parent, const lv_font_t* font, uint32_t color) {
    auto* label = lv_label_create(parent);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_font(label, font ? font : LV_FONT_DEFAULT, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

} // namespace

HdmiPresenter::HdmiPresenter(AssetManager& assets
#if USE_DESKTOP
                             , SDL_Window* reference_window
#endif
                             ) : assets_(assets) {
#if USE_DESKTOP
    if (initialize_desktop_display(reference_window) && initialize_layout()) {
        render(last_state_);
    } else {
        LOG_WARN("could not initialize the desktop HDMI presentation window");
    }
#else
    initialize();
    if (!display_) hotplug_timer_ = lv_timer_create(hotplug_timer_cb, 1000, this);
#endif
}

HdmiPresenter::~HdmiPresenter() {
    if (hotplug_timer_) {
        lv_timer_delete(hotplug_timer_);
        hotplug_timer_ = nullptr;
    }
    if (display_) {
        lv_display_delete(display_);
        display_ = nullptr;
    }
#if USE_DESKTOP && APP_ENABLE_HDMI_SIMULATOR
    if (desktop_texture_) SDL_DestroyTexture(desktop_texture_);
    if (desktop_renderer_) SDL_DestroyRenderer(desktop_renderer_);
    if (desktop_window_) SDL_DestroyWindow(desktop_window_);
#endif
}

bool HdmiPresenter::initialize() {
#if APP_ENABLE_HDMI_PRESENTER && !USE_DESKTOP
    platform::HdmiOutputInfo output;
    std::string error;
    if (!platform::find_connected_hdmi(output, error)) {
        LOG_INFO("HDMI presenter inactive: {}", error);
        return false;
    }

    display_ = lv_linux_drm_create();
    if (!display_) {
        LOG_WARN("could not create the HDMI LVGL display");
        return false;
    }
    if (lv_linux_drm_set_file(display_, output.device_path.c_str(), output.connector_id) != LV_RESULT_OK) {
        LOG_WARN("could not initialize HDMI display {} connector {}",
                 output.device_path, output.connector_id);
        lv_display_delete(display_);
        display_ = nullptr;
        return false;
    }
    LOG_INFO("HDMI song presentation active on {} connector {} at {}x{}",
             output.device_path, output.connector_id,
             lv_display_get_horizontal_resolution(display_),
             lv_display_get_vertical_resolution(display_));
#else
    LOG_INFO("HDMI song presentation is unsupported in this build");
    return false;
#endif

    if (!initialize_layout()) {
        lv_display_delete(display_);
        display_ = nullptr;
        return false;
    }
    render(last_state_);
    return true;
}

#if USE_DESKTOP
bool HdmiPresenter::initialize_desktop_display(SDL_Window* reference_window) {
#if APP_ENABLE_HDMI_SIMULATOR
    constexpr int32_t kPreferredWidth = 1280;
    constexpr int32_t kPreferredHeight = 720;
    int32_t window_x = SDL_WINDOWPOS_CENTERED;
    int32_t window_y = SDL_WINDOWPOS_CENTERED;
    int32_t window_width = kPreferredWidth;
    int32_t window_height = kPreferredHeight;

    if (reference_window) {
        int main_x = 0;
        int main_y = 0;
        int main_width = 0;
        int main_height = 0;
        SDL_GetWindowPosition(reference_window, &main_x, &main_y);
        SDL_GetWindowSize(reference_window, &main_width, &main_height);
        const int display_index = SDL_GetWindowDisplayIndex(reference_window);
        SDL_Rect bounds{};
        if (display_index >= 0 && SDL_GetDisplayBounds(display_index, &bounds) == 0) {
            window_x = main_x + main_width + 20;
            window_y = std::max(bounds.y + 20, main_y);
            const int available_width = std::max(480, bounds.x + bounds.w - window_x - 20);
            const int available_height = std::max(270, bounds.y + bounds.h - window_y - 20);
            window_width = std::min(kPreferredWidth,
                                    std::min(available_width, available_height * 16 / 9));
            window_width = std::max(480, window_width);
            window_height = window_width * 9 / 16;
        }
        (void)main_height;
    }

    desktop_window_ = SDL_CreateWindow("Chordlist — HDMI Presentation Preview",
                                      window_x,
                                      window_y,
                                      window_width,
                                      window_height,
                                      SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE);
    if (!desktop_window_) {
        LOG_ERROR("failed to create HDMI simulator window: {}", SDL_GetError());
        return false;
    }

    desktop_renderer_ = SDL_CreateRenderer(desktop_window_, -1,
                                            SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!desktop_renderer_) desktop_renderer_ = SDL_CreateRenderer(desktop_window_, -1, SDL_RENDERER_ACCELERATED);
    if (!desktop_renderer_) desktop_renderer_ = SDL_CreateRenderer(desktop_window_, -1, SDL_RENDERER_SOFTWARE);
    if (!desktop_renderer_) {
        LOG_ERROR("failed to create HDMI simulator renderer: {}", SDL_GetError());
        return false;
    }
    if (SDL_RenderSetLogicalSize(desktop_renderer_, window_width, window_height) != 0) {
        LOG_ERROR("failed to set HDMI simulator logical size: {}", SDL_GetError());
        return false;
    }

    desktop_texture_ = SDL_CreateTexture(desktop_renderer_, SDL_PIXELFORMAT_ARGB8888,
                                         SDL_TEXTUREACCESS_STREAMING, window_width, window_height);
    if (!desktop_texture_) {
        LOG_ERROR("failed to create HDMI simulator texture: {}", SDL_GetError());
        return false;
    }
    SDL_SetTextureBlendMode(desktop_texture_, SDL_BLENDMODE_NONE);
    SDL_RaiseWindow(desktop_window_);

    width_ = window_width;
    height_ = window_height;
    display_ = lv_display_create(width_, height_);
    if (!display_) return false;
    desktop_framebuffer_.resize(static_cast<size_t>(width_) * static_cast<size_t>(height_));
    lv_display_set_driver_data(display_, this);
    lv_display_set_color_format(display_, LV_COLOR_FORMAT_XRGB8888);
    lv_display_set_buffers(display_, desktop_framebuffer_.data(), nullptr,
                           desktop_framebuffer_.size() * sizeof(desktop_framebuffer_[0]),
                           LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display_, desktop_flush_cb);
    LOG_INFO("desktop HDMI presentation preview initialized at {}x{}", width_, height_);
    return true;
#else
    (void)reference_window;
    return false;
#endif
}

void HdmiPresenter::desktop_flush_cb(lv_display_t* display,
                                     const lv_area_t* area,
                                     uint8_t* px_map) {
    LV_UNUSED(area);
    LV_UNUSED(px_map);
    auto* presenter = static_cast<HdmiPresenter*>(lv_display_get_driver_data(display));
    if (presenter && lv_display_flush_is_last(display)) presenter->present_desktop_frame();
    lv_display_flush_ready(display);
}

void HdmiPresenter::present_desktop_frame() {
    if (!desktop_renderer_ || !desktop_texture_) return;
    SDL_UpdateTexture(desktop_texture_, nullptr, desktop_framebuffer_.data(), width_ * sizeof(uint32_t));
    SDL_SetRenderDrawColor(desktop_renderer_, 0x10, 0x18, 0x20, 0xff);
    SDL_RenderClear(desktop_renderer_);
    SDL_RenderCopy(desktop_renderer_, desktop_texture_, nullptr, nullptr);
    SDL_RenderPresent(desktop_renderer_);
    if (desktop_capture_pending_) {
        const char* path = std::getenv("CHORDLIST_HDMI_SIMULATOR_CAPTURE");
        if (path && *path) {
            std::vector<uint8_t> pixels(static_cast<size_t>(width_) * height_ * 4U);
            if (SDL_ConvertPixels(width_, height_, SDL_PIXELFORMAT_ARGB8888,
                                  desktop_framebuffer_.data(), width_ * 4,
                                  SDL_PIXELFORMAT_RGBA32, pixels.data(), width_ * 4) == 0) {
                png_image image{};
                image.version = PNG_IMAGE_VERSION;
                image.width = static_cast<png_uint_32>(width_);
                image.height = static_cast<png_uint_32>(height_);
                image.format = PNG_FORMAT_RGBA;
                if (!png_image_write_to_file(&image, path, 0, pixels.data(), 0, nullptr)) {
                    LOG_WARN("HDMI simulator screenshot failed: {}", image.message);
                } else {
                    LOG_INFO("HDMI simulator screen captured: {}", path);
                }
            } else {
                LOG_WARN("HDMI simulator pixel conversion failed: {}", SDL_GetError());
            }
        }
        desktop_capture_pending_ = false;
    }
}
#endif

bool HdmiPresenter::initialize_layout() {
    width_ = lv_display_get_horizontal_resolution(display_);
    height_ = lv_display_get_vertical_resolution(display_);
#if USE_DESKTOP && LV_USE_PERF_MONITOR
    lv_sysmon_hide_performance(display_);
#endif
    const float minimum_scale = USE_DESKTOP ? 0.5F : 0.75F;
    scale_ = std::clamp(std::min(width_ / 1280.0F, height_ / 720.0F), minimum_scale, 2.0F);
    title_font_ = assets_.load_unicode_font(static_cast<uint32_t>(std::lround(40.0F * scale_)));
    meta_font_ = assets_.load_unicode_font(static_cast<uint32_t>(std::lround(18.0F * scale_)));
    lyric_font_ = assets_.load_unicode_font(static_cast<uint32_t>(std::lround(29.0F * scale_)));

    screen_ = lv_display_get_screen_active(display_);
    if (!screen_) return false;
    lv_obj_remove_style_all(screen_);
    lv_obj_set_size(screen_, width_, height_);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(kBackground), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);

    const int32_t margin = static_cast<int32_t>(std::lround(48.0F * scale_));
    const int32_t top = static_cast<int32_t>(std::lround(24.0F * scale_));
    const int32_t title_height = static_cast<int32_t>(std::lround(56.0F * scale_));
    const int32_t content_width = width_ - margin * 2;
    const int32_t title_width = content_width * 60 / 100;
    const int32_t header_gap = static_cast<int32_t>(std::lround(12.0F * scale_));
    const int32_t artist_y = top + title_height + static_cast<int32_t>(6.0F * scale_);
    const int32_t artist_height = static_cast<int32_t>(std::lround(24.0F * scale_));
    const int32_t chords_height = static_cast<int32_t>(std::lround(25.0F * scale_));
    const int32_t chords_y = top + (title_height - chords_height) / 2;
    const int32_t chords_x = margin + title_width + header_gap;
    const int32_t chords_width = width_ - margin - chords_x;
    const int32_t rule_y = artist_y + artist_height + static_cast<int32_t>(12.0F * scale_);

    title_label_ = create_label(screen_, title_font_, kAccent);
    lv_obj_set_pos(title_label_, margin, top);
    lv_obj_set_size(title_label_, title_width, title_height);

    artist_label_ = create_label(screen_, meta_font_, kMuted);
    lv_obj_set_pos(artist_label_, margin, artist_y);
    lv_obj_set_size(artist_label_, width_ - margin * 2, artist_height);

    chords_label_ = create_label(screen_, meta_font_, kAccent);
    lv_obj_set_pos(chords_label_, chords_x, chords_y);
    lv_obj_set_size(chords_label_, chords_width, chords_height);
    lv_obj_set_style_text_align(chords_label_, LV_TEXT_ALIGN_RIGHT, 0);

    rule_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(rule_);
    lv_obj_set_pos(rule_, margin, rule_y);
    lv_obj_set_size(rule_, width_ - margin * 2, std::max<int32_t>(1, static_cast<int32_t>(2 * scale_)));
    lv_obj_set_style_bg_color(rule_, lv_color_hex(0x304455), 0);
    lv_obj_set_style_bg_opa(rule_, LV_OPA_COVER, 0);

    const int32_t lyrics_top = rule_y + static_cast<int32_t>(20.0F * scale_);
    const int32_t footer_y = height_ - static_cast<int32_t>(32.0F * scale_);
    const int32_t row_height = std::max<int32_t>(28, (footer_y - lyrics_top) /
                                                       static_cast<int32_t>(lyric_labels_.size()));
    for (size_t i = 0; i < lyric_labels_.size(); ++i) {
        lyric_labels_[i] = create_label(screen_, lyric_font_, kText);
        lv_label_set_recolor(lyric_labels_[i], true);
        lv_obj_set_pos(lyric_labels_[i], margin,
                       lyrics_top + static_cast<int32_t>(i) * row_height);
        lv_obj_set_size(lyric_labels_[i], width_ - margin * 2, row_height - 4);
    }

    footer_label_ = create_label(screen_, meta_font_, kMuted);
    lv_label_set_text(footer_label_, USE_DESKTOP ? "CHORDLIST  |  HDMI PRESENTATION PREVIEW"
                                                 : "CHORDLIST  |  NAVIGATE ON CARDPUTER");
    lv_obj_set_pos(footer_label_, margin, footer_y);
    lv_obj_set_size(footer_label_, width_ - margin * 2, static_cast<int32_t>(24.0F * scale_));
    return true;
}

void HdmiPresenter::update(const SongPresentationState& state) {
    last_state_ = state;
    if (!display_ || !screen_) return;
    render(state);
}

void HdmiPresenter::toggle_light_mode() {
    if (!display_ || !screen_) return;
    light_mode_ = !light_mode_;
    const uint32_t background = light_mode_ ? kLightBackground : kBackground;
    const uint32_t text = light_mode_ ? kLightText : kText;
    const uint32_t muted = light_mode_ ? kLightMuted : kMuted;
    const uint32_t accent = light_mode_ ? kLightAccent : kAccent;
    lv_obj_set_style_bg_color(screen_, lv_color_hex(background), 0);
    lv_obj_set_style_text_color(title_label_, lv_color_hex(accent), 0);
    lv_obj_set_style_text_color(artist_label_, lv_color_hex(muted), 0);
    lv_obj_set_style_text_color(chords_label_, lv_color_hex(accent), 0);
    lv_obj_set_style_text_color(footer_label_, lv_color_hex(muted), 0);
    lv_obj_set_style_bg_color(rule_, lv_color_hex(light_mode_ ? 0xCAD3DC : 0x304455), 0);
    for (auto* label : lyric_labels_) {
        lv_obj_set_style_text_color(label, lv_color_hex(text), 0);
    }
    render(last_state_);
}

void HdmiPresenter::desktop_window_exposed() {
#if USE_DESKTOP
    if (screen_) lv_obj_invalidate(screen_);
#endif
}

void HdmiPresenter::hotplug_timer_cb(lv_timer_t* timer) {
#if APP_ENABLE_HDMI_PRESENTER && !USE_DESKTOP
    auto* presenter = static_cast<HdmiPresenter*>(lv_timer_get_user_data(timer));
    if (!presenter || presenter->display_) return;

    platform::HdmiOutputInfo output;
    std::string error;
    if (!platform::find_connected_hdmi(output, error)) return;

    if (presenter->initialize()) {
        lv_timer_delete(presenter->hotplug_timer_);
        presenter->hotplug_timer_ = nullptr;
    }
#else
    (void)timer;
#endif
}

void HdmiPresenter::render(const SongPresentationState& state) {
#if USE_DESKTOP && APP_ENABLE_HDMI_SIMULATOR
    desktop_capture_pending_ = std::getenv("CHORDLIST_HDMI_SIMULATOR_CAPTURE") != nullptr;
#endif
    lv_label_set_text(title_label_, state.showing_song ? state.title.c_str() : "Chordlist");
    lv_label_set_text(artist_label_, state.showing_song ? state.artist.c_str()
                                                        : "Select a song on the Cardputer to share it");
    lv_label_set_text(chords_label_, state.showing_song ? state.chords.c_str() : "");

    for (size_t row = 0; row < lyric_labels_.size(); ++row) {
        const size_t line_index = state.scroll_line + row;
        if (!state.showing_song || line_index >= state.lines.size()) {
            lv_label_set_text(lyric_labels_[row], "");
            continue;
        }
        auto markup = chordlist::markup_line(state.lines[line_index]);
        if (light_mode_) {
            auto replace_color = [&markup](const std::string& from, const std::string& to) {
                size_t position = 0;
                while ((position = markup.find(from, position)) != std::string::npos) {
                    markup.replace(position, from.size(), to);
                    position += to.size();
                }
            };
            replace_color("#55D6A4", "#00805A");
            replace_color("#F4C95D", "#8A5A00");
        }
        lv_label_set_text(lyric_labels_[row], markup.c_str());
    }
}

bool HdmiPresenter::active() const {
    return display_ != nullptr;
}

} // namespace app
