/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "chordlist_viewer.h"
#include "hdmi_presenter.h"
#include "logger.h"
#include "linux_input.h"
#include "base_viewmodel.h"
#include "screenshot_service.h"
#include "theme.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE ""
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "chordlist-viewer.conf"
#endif

namespace app {
namespace {

void quit_requested_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* running = static_cast<bool*>(lv_observer_get_user_data(observer));
    if (running && lv_subject_get_int(subject)) {
        *running = false;
    }
}

struct DarkModePersistence {
    std::string config_path;
    bool last_dark_mode;
};

std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "chordlist-viewer" / "chordlist-viewer.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "chordlist-viewer" / "chordlist-viewer.conf").string();
        }
    }
    return APP_CONFIG_FILE;
#endif
}

void persist_dark_mode_observer(lv_observer_t* observer, lv_subject_t* subject) {
    auto* persistence = static_cast<DarkModePersistence*>(lv_observer_get_user_data(observer));
    if (!persistence) {
        return;
    }
    const bool dark_mode = lv_subject_get_int(subject) != 0;
    if (dark_mode == persistence->last_dark_mode) {
        return;
    }
    persistence->last_dark_mode = dark_mode;

    ApplicationConfig config;
    config.dark_mode = dark_mode;
    std::string error;
    if (save_application_config(persistence->config_path, config, error)) {
        LOG_INFO("saved config: {} (dark_mode={})",
                 persistence->config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to save config {}: {}", persistence->config_path, error);
    }
}

class ChordlistKeyRouter {
public:
    ChordlistKeyRouter(ChordlistViewer& viewer,
                       viewmodel::BaseViewModel& view_model,
                       HdmiPresenter& hdmi_presenter)
        : viewer_(viewer), view_model_(view_model), hdmi_presenter_(hdmi_presenter) {
        repeat_timer_ = lv_timer_create(repeat_timer_cb, 115, this);
        if (repeat_timer_) lv_timer_pause(repeat_timer_);
        platform::set_global_key_listener(global_key_listener, this);
        platform::set_key_release_listener(key_release_listener, this);
    }

    ~ChordlistKeyRouter() {
        platform::clear_key_release_listener(key_release_listener, this);
        platform::clear_global_key_listener(global_key_listener, this);
        if (repeat_timer_) lv_timer_delete(repeat_timer_);
    }

private:
    bool handle_key(uint32_t key, bool long_pressed) {
        if (!viewer_.showing_song() && key == '\t') {
            if (!long_pressed) viewer_.cycle_sort_mode();
            return true;
        }
        if (viewer_.search_input_active()) {
            if (long_pressed) return true;
            return viewer_.handle_search_input(key);
        }
        if (key == 'l' || key == 'L') {
            if (!long_pressed) hdmi_presenter_.toggle_light_mode();
            return true;
        }
        if (viewer_.showing_song() && (key == 'r' || key == 'R' || key == '-')) {
            if (!long_pressed) viewer_.adjust_auto_scroll_speed(false);
            return true;
        }
        if (viewer_.showing_song() && (key == 't' || key == 'T' || key == '+')) {
            if (!long_pressed) viewer_.adjust_auto_scroll_speed(true);
            return true;
        }
        if (key == '4' && !viewer_.showing_song()) {
            if (long_pressed) begin_repeat(key);
            else viewer_.previous();
            return true;
        }
        if (key == LV_KEY_BACKSPACE) {
            if (!long_pressed) viewer_.back();
            return true;
        }
        if (key == ' ') {
            viewer_.toggle_auto_scroll();
            return true;
        }
        if (key == LV_KEY_ESC || key == '4') {
            if (long_pressed) view_model_.request_quit();
            else pending_back_key_ = key;
            return true;
        }
        if (long_pressed) {
            if (is_repeatable_key(key)) {
                begin_repeat(key);
                return true;
            }
            return false;
        }
        if (repeat_key_ && repeat_key_ != key) stop_repeat();

        if (key == '5' || key == LV_KEY_LEFT || key == 'z') {
            if (viewer_.showing_song()) {
                if (key == '5') viewer_.scroll_up();
                else viewer_.back();
            } else viewer_.previous();
            return true;
        }
        if (key == '6') {
            if (viewer_.showing_song()) viewer_.scroll_down();
            else viewer_.next();
            return true;
        }
        if (key == '7') {
            if (viewer_.showing_song()) viewer_.open_previous();
            else viewer_.open_selected();
            return true;
        }
        if (key == LV_KEY_RIGHT || key == 'c') {
            if (viewer_.showing_song()) viewer_.scroll_down();
            else viewer_.next();
            return true;
        }
        if (key == LV_KEY_UP || key == 'f' || key == 'F') {
            if (viewer_.showing_song()) viewer_.scroll_up();
            else viewer_.previous();
            return true;
        }
        if (key == LV_KEY_DOWN || key == 'x' || key == 'X') {
            if (viewer_.showing_song()) viewer_.scroll_down();
            else viewer_.next();
            return true;
        }
        if (key == '8') {
            viewer_.open_random();
            return true;
        }
        if (key == LV_KEY_ENTER || key == 'C') {
            if (!viewer_.showing_song()) viewer_.open_selected();
            return true;
        }
        return false;
    }

    void handle_release(uint32_t key) {
        if (key == pending_back_key_) viewer_.back();
        if (key == pending_back_key_) pending_back_key_ = 0;
        if (key == repeat_key_) stop_repeat();
    }

    bool is_repeatable_key(uint32_t key) const {
        if (key == '4') return !viewer_.showing_song();
        if (key == '5' || key == '6' || key == LV_KEY_UP || key == LV_KEY_DOWN ||
            key == 'f' || key == 'F' || key == 'x' || key == 'X') return true;
        if (key == LV_KEY_RIGHT || key == 'c' || key == 'C') return true;
        return (key == LV_KEY_LEFT || key == 'z' || key == 'Z') && !viewer_.showing_song();
    }

    void begin_repeat(uint32_t key) {
        if (!repeat_timer_) return;
        repeat_key_ = key;
        lv_timer_resume(repeat_timer_);
        lv_timer_reset(repeat_timer_);
    }

    void stop_repeat() {
        repeat_key_ = 0;
        if (repeat_timer_) lv_timer_pause(repeat_timer_);
    }

    static void repeat_timer_cb(lv_timer_t* timer) {
        auto* router = static_cast<ChordlistKeyRouter*>(lv_timer_get_user_data(timer));
        if (router && router->repeat_key_) router->handle_key(router->repeat_key_, false);
    }

    static bool global_key_listener(uint32_t key,
                                    const char*,
                                    bool long_pressed,
                                    void* user_data) {
        auto* controller = static_cast<ChordlistKeyRouter*>(user_data);
        return controller && controller->handle_key(key, long_pressed);
    }

    static void key_release_listener(uint32_t key, const char*, void* user_data) {
        auto* controller = static_cast<ChordlistKeyRouter*>(user_data);
        if (controller) {
            controller->handle_release(key);
        }
    }

    ChordlistViewer& viewer_;
    viewmodel::BaseViewModel& view_model_;
    HdmiPresenter& hdmi_presenter_;
    uint32_t pending_back_key_{0};
    uint32_t repeat_key_{0};
    lv_timer_t* repeat_timer_{nullptr};
};

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    std::string framebuffer;
    if (const char* override_path = std::getenv("LV_LINUX_FBDEV_DEVICE"); override_path && *override_path) {
        framebuffer = override_path;
    } else {
        std::ifstream fb_map("/proc/fb");
        std::string line;
        while (std::getline(fb_map, line)) {
            if (line.find("fb_st7789v") == std::string::npos) continue;
            const auto space = line.find(' ');
            if (space != std::string::npos) framebuffer = "/dev/" + line.substr(0, space);
            break;
        }
    }
    if (framebuffer.empty() && APP_FRAMEBUFFER_DEVICE[0] != '\0') framebuffer = APP_FRAMEBUFFER_DEVICE;
    if (framebuffer.empty()) {
        LOG_ERROR("no fb_st7789v framebuffer found; set LV_LINUX_FBDEV_DEVICE to override");
        lv_display_delete(display);
        return nullptr;
    }
    if (lv_linux_fbdev_set_file(display, framebuffer.c_str()) != LV_RESULT_OK) {
        LOG_ERROR("failed to open framebuffer {}", framebuffer);
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("chordlist");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    viewmodel::BaseViewModel view_model;
    const std::string user_config_path = writable_config_path();
    std::string loaded_config_path = APP_CONFIG_FILE;
    if (user_config_path != APP_CONFIG_FILE) {
        std::error_code filesystem_error;
        if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
            loaded_config_path = user_config_path;
        }
    }

    ApplicationConfig config;
    std::string config_error;
    if (load_application_config(loaded_config_path, config, config_error)) {
        view_model.set_dark_mode(config.dark_mode);
        LOG_INFO("loaded config: {} (dark_mode={})",
                 loaded_config_path,
                 config.dark_mode ? "yes" : "no");
    } else {
        LOG_WARN("failed to load config {}: {}; using defaults", loaded_config_path, config_error);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    auto* standard_font = assets.load_standard_font(14);
    view::apply_lvgl_theme(display,
                           view_model.is_dark_mode(),
                           standard_font ? standard_font : LV_FONT_DEFAULT);

#if USE_DESKTOP
    simulator_frame.bind_dark_mode(view_model.dark_mode_subject());
#endif

    HdmiPresenter hdmi_presenter(assets
#if USE_DESKTOP
                                 , simulator_frame.window()
#endif
                                 );
#if USE_DESKTOP
    simulator_frame.set_secondary_window_exposed_handler([&hdmi_presenter]() {
        hdmi_presenter.desktop_window_exposed();
    });
#endif
    ChordlistViewer viewer(assets);
    viewer.set_presentation_listener([&hdmi_presenter](const SongPresentationState& state) {
        hdmi_presenter.update(state);
    });
    lv_screen_load(viewer.create_screen());
    ChordlistKeyRouter key_router(viewer, view_model, hdmi_presenter);

    DarkModePersistence dark_mode_persistence{user_config_path, view_model.is_dark_mode()};
    auto* dark_mode_observer = lv_subject_add_observer(view_model.dark_mode_subject(),
                                                        persist_dark_mode_observer,
                                                        &dark_mode_persistence);

    bool running = true;
    auto* quit_observer = lv_subject_add_observer(view_model.quit_requested_subject(),
                                                  quit_requested_observer,
                                                  &running);

    LOG_INFO("LVGL app started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    bool initial_capture_done = false;
    while (running
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        lv_timer_handler();
        if (!initial_capture_done && std::getenv("CHORDLIST_SIMULATOR_CAPTURE")) {
            const auto capture = platform::screenshot::capture_active_screen();
            if (capture.success) LOG_INFO("initial simulator screen captured: {}", capture.path);
            else LOG_WARN("initial simulator capture failed: {}", capture.error);
            initial_capture_done = true;
        }
        lv_delay_ms(5);
    }

    if (quit_observer) {
        lv_observer_remove(quit_observer);
    }
    if (dark_mode_observer) {
        lv_observer_remove(dark_mode_observer);
    }

    return 0;
}

} // namespace app
