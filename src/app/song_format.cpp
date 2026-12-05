#include "song_format.hpp"

#include <algorithm>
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

bool chord_token(const std::string &word) {
    if (word.empty()) return false;
    size_t i = 0;
    if (word[i] == '(' || word[i] == '[') ++i;
    if (i >= word.size() || std::string("ABCDEFGabcdefg").find(word[i]) == std::string::npos) return false;
    ++i;
    if (i < word.size() && (word[i] == '#' || word[i] == 'b')) ++i;
    for (; i < word.size(); ++i) {
        const char c = word[i];
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '#' || c == 'b' || c == '/' || c == '+' || c == '-')) return false;
    }
    return true;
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
