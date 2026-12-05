#pragma once

#include "lvgl.h"
#include "song_format.hpp"
#include "asset_manager.h"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace app {

struct SongPresentationState {
    bool showing_song{false};
    std::string title;
    std::string artist;
    std::string chords;
    std::vector<std::string> lines;
    size_t scroll_line{0};
};

class ChordlistViewer {
public:
    using PresentationListener = std::function<void(const SongPresentationState&)>;

    explicit ChordlistViewer(AssetManager& assets);
    lv_obj_t* create_screen();
    void set_presentation_listener(PresentationListener listener);

    void previous();
    void next();
    void open_selected();
    void open_previous();
    void open_random();
    void back();
    void toggle_auto_scroll();
    void adjust_auto_scroll_speed(bool faster);
    void scroll_up();
    void scroll_down();
    void cycle_sort_mode();
    bool search_input_active() const;
    bool handle_search_input(uint32_t key);
    bool showing_song() const;

private:
    struct SongFile {
        std::string path;
        std::string title;
        std::string artist;
    };

    void scan_folder(const std::string& folder, bool include_artist_folders,
                     const std::string& fallback_artist = {});
    void refresh_visible_songs();
    void auto_scroll_tick();
    static void auto_scroll_timer_cb(lv_timer_t* timer);
    void render();
    void publish_presentation_state();
    void add_label(const std::string& text,
                   int x,
                   int y,
                   int width,
                   int height,
                   uint32_t color,
                   const lv_font_t* font,
                   bool recolor = false,
                   lv_text_align_t align = LV_TEXT_ALIGN_LEFT);

    lv_obj_t* screen_{nullptr};
    lv_obj_t* content_{nullptr};
    std::vector<SongFile> songs_;
    size_t selected_{0};
    size_t first_visible_{0};
    size_t scroll_line_{0};
    bool showing_song_{false};
    enum class ListMode { Artist, Title, Search };
    ListMode list_mode_{ListMode::Artist};
    bool search_input_active_{false};
    bool search_submitted_{false};
    std::string search_query_;
    std::vector<size_t> visible_songs_;
    bool auto_scroll_enabled_{false};
    uint32_t auto_scroll_interval_ms_{2200};
    lv_timer_t* auto_scroll_timer_{nullptr};
    std::string song_folder_;
    chordlist::Song current_song_;
    const lv_font_t* body_font_{nullptr};
    const lv_font_t* title_font_{nullptr};
    const lv_font_t* unicode_font_{nullptr};
    const lv_font_t* unicode_title_font_{nullptr};
    PresentationListener presentation_listener_;
};

} // namespace app
