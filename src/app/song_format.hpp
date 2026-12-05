#pragma once

#include <string>
#include <vector>

namespace chordlist {

struct Song {
    std::string title;
    std::string artist;
    std::string chords;
    std::vector<std::string> lines;
};

Song parse_song(const std::string &text, const std::string &fallback_title);
std::string markup_line(const std::string &line);

} // namespace chordlist
