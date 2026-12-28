#include "drawing.hpp"

#include "canvas.hpp"

#include <algorithm>

std::string shorten(const std::string& text, float size, float room) {
    if (Canvas::text_width(text, size) <= room) return text;
    const auto whole = [&](std::size_t at) { // not inside a character
        while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xc0) == 0x80) ++at;
        return at;
    };
    for (std::size_t left = text.size() / 2, right = left;;) {
        const auto shorter = text.substr(0, whole(left)) + "…" + text.substr(whole(right));
        if (left == 0 || Canvas::text_width(shorter, size) <= room) return shorter;
        --left;
        right = std::min(right + 1, text.size());
    }
}

std::vector<std::string> wrap(const std::string& text, float size, float room, std::size_t most) {
    std::vector<std::string> lines;
    std::string line, word;
    const auto add = [&] {
        if (word.empty()) return;
        const auto longer = line.empty() ? word : line + " " + word;
        if (Canvas::text_width(longer, size) <= room) {
            line = longer;
        } else {
            if (!line.empty()) lines.push_back(line);
            line = shorten(word, size, room);
        }
        word.clear();
    };
    for (const char c : text) {
        if (c == ' ' || c == '\n') add();
        else word += c;
        if (c == '\n' && !line.empty()) lines.push_back(line), line.clear();
    }
    add();
    if (!line.empty()) lines.push_back(line);
    if (lines.size() > most) lines.resize(most), lines.back() += " …";
    return lines;
}
