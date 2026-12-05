#include "chordlist_viewer.h"

#include "asset_manager.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <sys/stat.h>
#include <cstdint>
#include <cctype>
#include <utility>

#ifndef APP_SAMPLE_SONGS_DIR
#define APP_SAMPLE_SONGS_DIR "assets/songs"
#endif

namespace app {
namespace {

std::string file_title(const std::string& path) {
    const auto slash = path.find_last_of('/');
    const auto dot = path.find_last_of('.');
    const size_t start = slash == std::string::npos ? 0 : slash + 1;
    return path.substr(start, (dot == std::string::npos || dot < start ? path.size() : dot) - start);
}

std::string read_file(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string normalize_search(std::string text) {
    const std::pair<std::string, std::string> umlauts[] = {
        {"\xC3\x84", "\xC3\xA4"}, {"\xC3\x96", "\xC3\xB6"},
        {"\xC3\x9C", "\xC3\xBC"}, {"\xE1\xBA\x9E", "\xC3\x9F"}
    };
    for (const auto& pair : umlauts) {
        size_t pos = 0;
        while ((pos = text.find(pair.first, pos)) != std::string::npos) {
            text.replace(pos, pair.first.size(), pair.second);
            pos += pair.second.size();
        }
    }
    for (char& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const std::pair<std::string, std::string> folded[] = {
        {"\xC3\xA4", "a"}, {"\xC3\xB6", "o"}, {"\xC3\xBC", "u"}, {"\xC3\x9F", "ss"}
    };
    for (const auto& pair : folded) {
        size_t pos = 0;
        while ((pos = text.find(pair.first, pos)) != std::string::npos) {
            text.replace(pos, pair.first.size(), pair.second);
            pos += pair.second.size();
        }
    }
    return text;
}

bool contains_unicode(const std::string& text) {
    for (size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        if (first < 0x80) { ++i; continue; }
        uint32_t codepoint = 0;
        size_t length = 0;
        if ((first & 0xE0) == 0xC0) { codepoint = first & 0x1F; length = 2; }
        else if ((first & 0xF0) == 0xE0) { codepoint = first & 0x0F; length = 3; }
        else if ((first & 0xF8) == 0xF0) { codepoint = first & 0x07; length = 4; }
        else { ++i; continue; }
        if (i + length > text.size()) break;
        for (size_t j = 1; j < length; ++j)
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[i + j]) & 0x3F);
        if (codepoint > 0x7F) return true;
        i += length;
    }
    return false;
}

} // namespace

ChordlistViewer::ChordlistViewer(AssetManager& assets) {
    std::srand(static_cast<unsigned>(std::time(nullptr)));
    body_font_ = assets.load_standard_font(10, StandardFontWeight::Regular);
    title_font_ = assets.load_standard_font(14, StandardFontWeight::Regular);
    unicode_font_ = assets.load_unicode_font(10);
    unicode_title_font_ = assets.load_unicode_font(14);
    if (!body_font_) body_font_ = &lv_font_montserrat_10;
    if (!title_font_) title_font_ = &lv_font_montserrat_14;
    if (!unicode_font_) unicode_font_ = title_font_;
    if (!unicode_title_font_) unicode_title_font_ = title_font_;
    if (const char* configured = std::getenv("CHORDLIST_DIR"); configured && *configured) {
        song_folder_ = configured;
    } else {
        const char* home = std::getenv("HOME");
        song_folder_ = (home && *home) ? std::string(home) + "/chordlist" : "/home/pi/chordlist";
    }

    scan_folder(song_folder_, true);
    if (songs_.empty()) {
        scan_folder(APP_SAMPLE_SONGS_DIR, false);
    }
    refresh_visible_songs();
}

void ChordlistViewer::scan_folder(const std::string& folder, bool include_artist_folders,
                                 const std::string& fallback_artist) {
    DIR* directory = opendir(folder.c_str());
    if (!directory) return;

    dirent* entry = nullptr;
    while ((entry = readdir(directory)) != nullptr) {
        const std::string name = entry->d_name;
        if (name.empty() || name.front() == '.') continue;

        const std::string path = folder + "/" + name;
        struct stat info{};
        if (stat(path.c_str(), &info) != 0) continue;
        if (S_ISDIR(info.st_mode) && include_artist_folders) {
            scan_folder(path, false, name);
            continue;
        }
        if (!S_ISREG(info.st_mode) || info.st_size > 2 * 1024 * 1024 ||
            name.size() < 4 || name.substr(name.size() - 3) != ".md") continue;

        const auto parsed = chordlist::parse_song(read_file(path), file_title(path));
        songs_.push_back({path, parsed.title, parsed.artist.empty() ? fallback_artist : parsed.artist});
    }
    closedir(directory);

    std::sort(songs_.begin(), songs_.end(), [](const SongFile& left, const SongFile& right) {
        if (left.artist != right.artist) return left.artist < right.artist;
        return left.title < right.title;
    });
}

void ChordlistViewer::refresh_visible_songs() {
    visible_songs_.clear();
    if (list_mode_ == ListMode::Search && search_input_active_) {
        selected_ = first_visible_ = 0;
        return;
    }
    const std::string query = normalize_search(search_query_);
    for (size_t i = 0; i < songs_.size(); ++i) {
        if (list_mode_ == ListMode::Search && search_submitted_ && !query.empty()) {
            const std::string haystack = normalize_search(songs_[i].title + " " + songs_[i].artist);
            if (haystack.find(query) == std::string::npos) continue;
        }
        visible_songs_.push_back(i);
    }
    std::sort(visible_songs_.begin(), visible_songs_.end(), [this](size_t a, size_t b) {
        const auto& left = songs_[a];
        const auto& right = songs_[b];
        if (list_mode_ == ListMode::Title && left.title != right.title) return left.title < right.title;
        if (left.artist != right.artist) return left.artist < right.artist;
        return left.title < right.title;
    });
    selected_ = first_visible_ = 0;
}

lv_obj_t* ChordlistViewer::create_screen() {
    auto_scroll_timer_ = lv_timer_create(auto_scroll_timer_cb, auto_scroll_interval_ms_, this);
    if (auto_scroll_timer_) lv_timer_pause(auto_scroll_timer_);
    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(screen_);
    lv_obj_clear_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(screen_, 320, 170);
    lv_obj_set_style_bg_color(screen_, lv_color_hex(0x101820), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);

    auto* top_rule = lv_obj_create(screen_);
    lv_obj_remove_style_all(top_rule);
    lv_obj_set_size(top_rule, 304, 1);
    lv_obj_set_pos(top_rule, 8, 24);
    lv_obj_set_style_bg_color(top_rule, lv_color_hex(0x304455), 0);
    lv_obj_set_style_bg_opa(top_rule, LV_OPA_COVER, 0);

    auto* bottom_rule = lv_obj_create(screen_);
    lv_obj_remove_style_all(bottom_rule);
    lv_obj_set_size(bottom_rule, 304, 1);
    lv_obj_set_pos(bottom_rule, 8, 151);
    lv_obj_set_style_bg_color(bottom_rule, lv_color_hex(0x304455), 0);
    lv_obj_set_style_bg_opa(bottom_rule, LV_OPA_COVER, 0);

    content_ = lv_obj_create(screen_);
    lv_obj_remove_style_all(content_);
    lv_obj_set_pos(content_, 0, 0);
    lv_obj_set_size(content_, 320, 170);
    lv_obj_clear_flag(content_, LV_OBJ_FLAG_SCROLLABLE);
    render();
    return screen_;
}

void ChordlistViewer::set_presentation_listener(PresentationListener listener) {
    presentation_listener_ = std::move(listener);
    publish_presentation_state();
}

void ChordlistViewer::publish_presentation_state() {
    if (!presentation_listener_) return;
    SongPresentationState state;
    state.showing_song = showing_song_;
    state.title = showing_song_ ? current_song_.title : std::string{};
    state.artist = showing_song_ ? current_song_.artist : std::string{};
    state.chords = showing_song_ ? current_song_.chords : std::string{};
    state.lines = showing_song_ ? current_song_.lines : std::vector<std::string>{};
    state.scroll_line = showing_song_ ? scroll_line_ : 0;
    presentation_listener_(state);
}

void ChordlistViewer::add_label(const std::string& text,
                                int x,
                                int y,
                                int width,
                                int height,
                                uint32_t color,
                                const lv_font_t* font,
                                bool recolor,
                                lv_text_align_t align) {
    auto* label = lv_label_create(content_);
    lv_label_set_text(label, text.c_str());
    lv_label_set_recolor(label, recolor);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, align, 0);
}

void ChordlistViewer::render() {
    if (!screen_ || !content_) return;
    publish_presentation_state();
    lv_obj_clean(content_);

    const std::string title = showing_song_ ? current_song_.title : "chordlist";
    add_label(title, 8, 3, showing_song_ ? 198 : 92, 18, 0xF4C95D,
              showing_song_ && contains_unicode(title) ? unicode_title_font_ : title_font_);
    if (showing_song_) {
        const auto* artist_font = contains_unicode(current_song_.artist)
                                      ? unicode_font_
                                      : &lv_font_montserrat_10;
        add_label(current_song_.artist, 204, 7, 104, 16, 0x9FB3C8, artist_font, false, LV_TEXT_ALIGN_RIGHT);
    } else {
        std::string mode_label = list_mode_ == ListMode::Artist ? "ARTIST" :
                                 list_mode_ == ListMode::Title ? "TITLE" :
                                 search_query_.empty() ? "SEARCH" : search_query_;
        if (list_mode_ == ListMode::Search && search_input_active_ && !search_query_.empty()) mode_label += "_";
        add_label(mode_label, 104, 7, 140, 16, 0x9FB3C8, &lv_font_montserrat_10, false, LV_TEXT_ALIGN_CENTER);
        add_label(std::to_string(visible_songs_.size()) + " SONGS", 246, 7, 62, 16,
                  0x9FB3C8, &lv_font_montserrat_10, false, LV_TEXT_ALIGN_RIGHT);
    }

    if (!showing_song_) {
        if (search_input_active_) {
            add_label("Search songs", 12, 49, 296, 18, 0xF4C95D, &lv_font_montserrat_12);
            add_label(search_query_ + "_", 12, 76, 296, 24, 0xFFFFFF, body_font_);
            add_label("TYPE QUERY   ENTER SEARCH   TAB MODE", 12, 154, 296, 13,
                      0x9FB3C8, &lv_font_montserrat_10);
            return;
        }
        if (visible_songs_.empty()) {
            const bool no_library = songs_.empty();
            add_label(no_library ? "No .md songs found" : "No matching songs", 10, 52, 300, 18, 0xFFFFFF, &lv_font_montserrat_12);
            if (no_library) {
                add_label("Folder: " + song_folder_, 10, 76, 300, 28, 0x9FB3C8, body_font_);
                add_label("Copy songs here, then restart", 10, 112, 300, 16, 0x9FB3C8, body_font_);
            }
        } else {
            if (selected_ >= visible_songs_.size()) selected_ = visible_songs_.size() - 1;
            if (selected_ < first_visible_) first_visible_ = selected_;
            if (selected_ >= first_visible_ + 5) first_visible_ = selected_ - 4;
            for (size_t row = 0; row < 5 && first_visible_ + row < visible_songs_.size(); ++row) {
                const size_t position = first_visible_ + row;
                const size_t index = visible_songs_[position];
                const int y = 31 + static_cast<int>(row) * 22;
                if (position == selected_) {
                    auto* highlight = lv_obj_create(content_);
                    lv_obj_remove_style_all(highlight);
                    lv_obj_set_pos(highlight, 8, y);
                    lv_obj_set_size(highlight, 304, 21);
                    lv_obj_set_style_bg_color(highlight, lv_color_hex(0x263B4A), 0);
                    lv_obj_set_style_bg_opa(highlight, LV_OPA_COVER, 0);
                    lv_obj_set_style_radius(highlight, 3, 0);
                }
                const auto& song = songs_[index];
                const bool focused = position == selected_;
                std::string row_text = focused ? "> " : "  ";
                row_text += song.title;
                if (!song.artist.empty()) row_text += "  /  " + song.artist;
                auto* item = lv_label_create(content_);
                lv_label_set_text(item, row_text.c_str());
                lv_label_set_long_mode(item, LV_LABEL_LONG_DOT);
                lv_obj_set_pos(item, 12, y + 2);
                lv_obj_set_size(item, 296, 18);
                lv_obj_set_style_text_font(item, contains_unicode(row_text) ? unicode_font_ : body_font_, 0);
                lv_obj_set_style_text_color(item, lv_color_hex(focused ? 0xFFFFFF : 0xB7C7D6), 0);
            }
        }
        const char* list_hints[] = {"4 UP", "5 UP", "6 DOWN", "7 OPEN", "8 SHUFFLE"};
        for (size_t i = 0; i < 5; ++i)
            add_label(list_hints[i], 8 + static_cast<int>(i) * 61, 154, i == 4 ? 60 : 61, 13,
                      0x9FB3C8, body_font_, false, LV_TEXT_ALIGN_CENTER);
        return;
    }

    const std::string byline = current_song_.artist +
        (current_song_.chords.empty() ? "" : "  |  " + current_song_.chords) +
        (auto_scroll_enabled_ ? "  |  AUTO" : "") + "  |  " +
        std::to_string(auto_scroll_interval_ms_) + "ms";
    add_label(byline, 8, 26, 304, 14, 0x9FB3C8, contains_unicode(byline) ? unicode_font_ : body_font_);
    const size_t visible = 6;
    for (size_t row = 0; row < visible && scroll_line_ + row < current_song_.lines.size(); ++row) {
        const auto& source_line = current_song_.lines[scroll_line_ + row];
        auto* line = lv_label_create(content_);
        const auto markup = chordlist::markup_line(source_line);
        lv_label_set_text(line, markup.c_str());
        lv_label_set_recolor(line, true);
        lv_label_set_long_mode(line, LV_LABEL_LONG_CLIP);
        lv_obj_set_pos(line, 10, 44 + static_cast<int>(row) * 17);
        lv_obj_set_size(line, 300, 16);
        lv_obj_set_style_text_font(line, contains_unicode(source_line) ? unicode_font_ : body_font_, 0);
        lv_obj_set_style_text_color(line, lv_color_hex(0xE7EDF2), 0);
    }
    const char* song_hints[] = {"4 BACK", "5 UP", "6 DOWN", "7 PREV", "8 SKIP"};
    for (size_t i = 0; i < 5; ++i)
        add_label(song_hints[i], 8 + static_cast<int>(i) * 61, 154, i == 4 ? 60 : 61, 13,
                  0x9FB3C8, body_font_, false, LV_TEXT_ALIGN_CENTER);
}

void ChordlistViewer::previous() {
    if (visible_songs_.empty()) return;
    if (selected_ > 0) --selected_;
    render();
}

void ChordlistViewer::next() {
    if (visible_songs_.empty()) return;
    if (selected_ + 1 < visible_songs_.size()) ++selected_;
    render();
}

void ChordlistViewer::open_selected() {
    if (visible_songs_.empty() || selected_ >= visible_songs_.size()) return;
    const auto& song_file = songs_[visible_songs_[selected_]];
    auto_scroll_enabled_ = false;
    if (auto_scroll_timer_) lv_timer_pause(auto_scroll_timer_);
    current_song_ = chordlist::parse_song(read_file(song_file.path), song_file.title);
    if (current_song_.artist.empty()) current_song_.artist = song_file.artist;
    showing_song_ = true;
    scroll_line_ = 0;
    render();
}

void ChordlistViewer::open_previous() {
    if (visible_songs_.empty()) return;
    selected_ = selected_ == 0 ? visible_songs_.size() - 1 : selected_ - 1;
    open_selected();
}

void ChordlistViewer::open_random() {
    if (visible_songs_.empty()) return;
    const size_t previous = selected_;
    if (visible_songs_.size() > 1) {
        selected_ = static_cast<size_t>(std::rand()) % visible_songs_.size();
        if (selected_ == previous) selected_ = (selected_ + 1) % visible_songs_.size();
    }
    open_selected();
}

void ChordlistViewer::back() {
    if (!showing_song_) return;
    auto_scroll_enabled_ = false;
    if (auto_scroll_timer_) lv_timer_pause(auto_scroll_timer_);
    showing_song_ = false;
    render();
}

void ChordlistViewer::toggle_auto_scroll() {
    if (!showing_song_ || !auto_scroll_timer_) return;
    auto_scroll_enabled_ = !auto_scroll_enabled_;
    if (auto_scroll_enabled_) lv_timer_resume(auto_scroll_timer_);
    else lv_timer_pause(auto_scroll_timer_);
    render();
}

void ChordlistViewer::adjust_auto_scroll_speed(bool faster) {
    constexpr uint32_t step_ms = 100;
    constexpr uint32_t min_interval_ms = 200;
    constexpr uint32_t max_interval_ms = 3000;
    if (faster) auto_scroll_interval_ms_ = std::max(min_interval_ms, auto_scroll_interval_ms_ - step_ms);
    else auto_scroll_interval_ms_ = std::min(max_interval_ms, auto_scroll_interval_ms_ + step_ms);
    if (auto_scroll_timer_) {
        lv_timer_set_period(auto_scroll_timer_, auto_scroll_interval_ms_);
        lv_timer_reset(auto_scroll_timer_);
    }
    render();
}

void ChordlistViewer::auto_scroll_timer_cb(lv_timer_t* timer) {
    auto* viewer = static_cast<ChordlistViewer*>(lv_timer_get_user_data(timer));
    if (viewer) viewer->auto_scroll_tick();
}

void ChordlistViewer::auto_scroll_tick() {
    if (!auto_scroll_enabled_ || !showing_song_) return;
    if (scroll_line_ + 6 < current_song_.lines.size()) {
        ++scroll_line_;
        render();
    } else {
        auto_scroll_enabled_ = false;
        if (auto_scroll_timer_) lv_timer_pause(auto_scroll_timer_);
        render();
    }
}

void ChordlistViewer::scroll_up() {
    if (scroll_line_ > 0) --scroll_line_;
    render();
}

void ChordlistViewer::scroll_down() {
    if (scroll_line_ + 6 < current_song_.lines.size()) ++scroll_line_;
    render();
}

void ChordlistViewer::cycle_sort_mode() {
    if (showing_song_) return;
    if (list_mode_ == ListMode::Artist) {
        list_mode_ = ListMode::Title;
        search_input_active_ = false;
        search_submitted_ = false;
    } else if (list_mode_ == ListMode::Title) {
        list_mode_ = ListMode::Search;
        search_query_.clear();
        search_submitted_ = false;
        search_input_active_ = true;
    } else {
        list_mode_ = ListMode::Artist;
        search_query_.clear();
        search_submitted_ = false;
        search_input_active_ = false;
    }
    refresh_visible_songs();
    render();
}

bool ChordlistViewer::search_input_active() const { return search_input_active_; }

bool ChordlistViewer::handle_search_input(uint32_t key) {
    if (!search_input_active_) return false;
    if (key == LV_KEY_ENTER) {
        search_input_active_ = false;
        search_submitted_ = true;
        refresh_visible_songs();
        render();
        return true;
    }
    if (key == LV_KEY_BACKSPACE) {
        if (!search_query_.empty()) {
            size_t pos = search_query_.size() - 1;
            while (pos > 0 && (static_cast<unsigned char>(search_query_[pos]) & 0xC0) == 0x80) --pos;
            search_query_.erase(pos);
            render();
        }
        return true;
    }
    if (key == LV_KEY_ESC) {
        list_mode_ = ListMode::Title;
        search_query_.clear();
        search_submitted_ = false;
        search_input_active_ = false;
        refresh_visible_songs();
        render();
        return true;
    }
    if (key >= 32 && key <= 126) {
        if (search_query_.size() < 80) search_query_.push_back(static_cast<char>(key));
        render();
    }
    return true;
}

bool ChordlistViewer::showing_song() const { return showing_song_; }

} // namespace app
