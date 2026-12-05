#include "song_format.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>

namespace chordlist {
namespace {

std::string trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    value = value.substr(first, last - first + 1);
    if (value.size() >= 2 && ((value.front() == '"' && value.back() == '"') ||
                              (value.front() == '\'' && value.back() == '\''))) {
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

bool note_name(const std::string &text) {
    if (text.empty() || std::string("ABCDEFGabcdefg").find(text[0]) == std::string::npos) return false;
    return text.size() == 1 || (text.size() == 2 && (text[1] == '#' || text[1] == 'b'));
}

bool chord_quality(const std::string &quality) {
    static constexpr std::array<const char *, 59> qualities = {
        "", "m", "min", "minor", "maj", "major", "M", "5",
        "m6", "min6", "6", "69", "6/9", "m7", "min7", "minor7",
        "7", "maj7", "major7", "M7", "mMaj7", "mM7", "minmaj7",
        "dim", "dim7", "o", "o7", "m7b5", "ø", "ø7", "aug", "+",
        "aug7", "+7", "sus", "sus2", "sus4", "7sus2", "7sus4",
        "m9", "min9", "9", "maj9", "M9", "m11", "min11", "11",
        "maj11", "M11", "m13", "min13", "13", "maj13", "M13",
        "add2", "add4", "add9", "add11", "7b5"
    };
    if (std::find_if(qualities.begin(), qualities.end(), [&quality](const char *candidate) {
            return quality == candidate;
        }) != qualities.end()) return true;

    static constexpr std::array<const char *, 9> altered_dominants = {
        "7#5", "7b9", "7#9", "7b13", "7#11", "9b5", "9#5", "9b9", "9#9"
    };
    return std::find_if(altered_dominants.begin(), altered_dominants.end(), [&quality](const char *candidate) {
        return quality == candidate;
    }) != altered_dominants.end();
}

bool chord_token(const std::string &word) {
    if (word.empty()) return false;
    size_t root_end = 1;
    if (word.size() > root_end && (word[root_end] == '#' || word[root_end] == 'b')) ++root_end;
    if (!note_name(word.substr(0, root_end))) return false;

    const std::string suffix = word.substr(root_end);
    if (chord_quality(suffix)) return true;

    const auto bass_separator = suffix.rfind('/');
    if (bass_separator == std::string::npos) return false;
    return chord_quality(suffix.substr(0, bass_separator)) &&
           note_name(suffix.substr(bass_separator + 1));
}

std::string color_chords(const std::string &text, char open, char close) {
    std::string result;
    for (size_t i = 0; i < text.size();) {
        if (text[i] != open) { result.push_back(text[i++]); continue; }
        const auto end = text.find(close, i + 1);
        if (end == std::string::npos) { result.push_back(text[i++]); continue; }
        const std::string candidate = text.substr(i + 1, end - i - 1);
        if (chord_token(candidate)) result += "#55D6A4 " + candidate + "#";
        else result += text.substr(i, end - i + 1);
        i = end + 1;
    }
    return result;
}

std::string unescape_yaml(std::string value) {
    value = trim(std::move(value));
    std::string decoded;
    decoded.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            const char next = value[++i];
            decoded.push_back(next == 'n' ? ' ' : next);
        } else decoded.push_back(value[i]);
    }
    return decoded;
}

} // namespace

Song parse_song(const std::string &text, const std::string &fallback_title) {
    Song song;
    song.title = fallback_title;
    std::istringstream input(text);
    std::string line;
    std::vector<std::string> body;
    bool frontmatter = false;
    bool frontmatter_closed = false;
    bool first_line = true;
    bool chordpro = false;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string clean = trim(line);
        if (first_line && clean == "---") { frontmatter = true; first_line = false; continue; }
        first_line = false;
        if (frontmatter && !frontmatter_closed) {
            if (clean == "---") { frontmatter = false; frontmatter_closed = true; continue; }
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
                const std::string key = trim(line.substr(0, colon));
                const std::string value = unescape_yaml(line.substr(colon + 1));
                if (key == "title" && !value.empty()) song.title = value;
                else if (key == "artist") song.artist = value;
                else if (key == "chords") song.chords = value;
            }
            continue;
        }
        if (clean.rfind("{", 0) == 0 && clean.back() == '}') chordpro = true;
        body.push_back(line);
    }

    for (const auto &raw : body) {
        const std::string clean = trim(raw);
        if (clean.empty()) { song.lines.emplace_back(); continue; }
        if (clean.rfind("{", 0) == 0 && clean.back() == '}') {
            const auto colon = clean.find(':');
            const std::string directive = clean.substr(1, (colon == std::string::npos ? clean.size() - 1 : colon - 1));
            const std::string value = colon == std::string::npos ? "" : trim(clean.substr(colon + 1, clean.size() - colon - 2));
            if (directive == "start_of_verse" || directive == "sov") song.lines.push_back("[" + (value.empty() ? "Verse" : value) + "]");
            else if (directive == "start_of_chorus" || directive == "soc") song.lines.push_back("[" + (value.empty() ? "Chorus" : value) + "]");
            else if (directive.rfind("start_of_", 0) == 0) song.lines.push_back("[" + value + "]");
            else if (directive == "comment" || directive == "c") song.lines.push_back(value);
            else if (directive == "chorus") song.lines.push_back("[Chorus]");
            else if (directive == "title" && song.title == fallback_title) song.title = value;
            else if (directive == "artist" && song.artist.empty()) song.artist = value;
            continue;
        }
        if (clean[0] == '%' && clean.find(':') != std::string::npos) continue;
        if (clean[0] == '#' && !chordpro) {
            size_t hashes = 0; while (hashes < clean.size() && clean[hashes] == '#') ++hashes;
            song.lines.push_back("[" + trim(clean.substr(hashes)) + "]"); continue;
        }
        if (clean.rfind("//", 0) == 0) { song.lines.push_back(trim(clean.substr(2))); continue; }
        song.lines.push_back(raw);
    }
    return song;
}

std::string markup_line(const std::string &line) {
    const std::string clean = trim(line);
    if (clean.size() >= 2 && clean.front() == '[') {
        const auto close = clean.find(']');
        if (close != std::string::npos) {
            const std::string heading = clean.substr(0, close + 1);
            const std::string progression = trim(clean.substr(close + 1));
            if (progression.empty()) return "#F4C95D " + heading + "#";
            return "#F4C95D " + heading + "#  #55D6A4 " + progression + "#";
        }
    }
    std::istringstream words(clean);
    std::string token;
    bool all_chords = !clean.empty();
    while (words >> token) if (!chord_token(token)) { all_chords = false; break; }
    if (all_chords) return "#55D6A4 " + clean + "#";
    return color_chords(color_chords(line, '(', ')'), '[', ']');
}

} // namespace chordlist
