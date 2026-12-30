#include "release.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>
#include <stdexcept>

// Only for what it unpacks PNG files with, which a zip uses too.
#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

namespace {
// As much of JSON as GitHub's answers need. Numbers stay text.
struct Value {
    std::string text; // of a string, a number, true, false or null
    std::vector<Value> list;
    std::map<std::string, Value> members;

    const Value& operator[](const char* name) const {
        static const Value none;
        const auto found = members.find(name);
        return found == members.end() ? none : found->second;
    }
};

class Reader {
public:
    explicit Reader(const std::string& text) : text_(text) {}
    Value read() {
        const auto value = one(0);
        if (next()) wrong();
        return value;
    }

private:
    const std::string& text_;
    std::size_t at_ = 0;

    [[noreturn]] static void wrong() { throw std::runtime_error("GitHub: JSON"); }
    char next() { // the next character that is not a space, 0 at the end
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\n' || text_[at_] == '\r' || text_[at_] == '\t')) ++at_;
        return at_ < text_.size() ? text_[at_] : '\0';
    }
    bool take(char c) {
        if (next() != c) return false;
        ++at_;
        return true;
    }
    unsigned unit() { // four hexadecimal digits
        const auto digits = text_.substr(std::min(at_, text_.size()), 4);
        if (digits.size() < 4 || digits.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) wrong();
        at_ += 4;
        return static_cast<unsigned>(std::strtoul(digits.c_str(), nullptr, 16));
    }
    std::string string() {
        if (!take('"')) wrong();
        std::string out;
        for (;;) {
            if (at_ >= text_.size()) wrong();
            const char c = text_[at_++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size()) wrong();
            const char escaped = text_[at_++];
            if (escaped == 'u') {
                auto code = unit();
                // Two of them make one character beyond the first 65536.
                if (code >= 0xd800 && code < 0xdc00 && text_.compare(at_, 2, "\\u") == 0) {
                    at_ += 2;
                    code = 0x10000 + ((code - 0xd800) << 10) + ((unit() - 0xdc00) & 0x3ff);
                }
                if (code < 0x80) {
                    out += static_cast<char>(code);
                } else {
                    const int more = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
                    out += static_cast<char>((0xff00 >> (more + 1) & 0xff) | code >> 6 * more);
                    for (int i = more; i--;) out += static_cast<char>(0x80 | (code >> 6 * i & 0x3f));
                }
            } else {
                out += escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped == 'r' ? '\r' : escaped;
            }
        }
    }
    Value one(int depth) {
        if (depth > 50) wrong();
        Value value;
        if (take('{')) {
            if (take('}')) return value;
            do {
                auto name = string();
                if (!take(':')) wrong();
                value.members[std::move(name)] = one(depth + 1);
            } while (take(','));
            if (!take('}')) wrong();
        } else if (take('[')) {
            if (take(']')) return value;
            do value.list.push_back(one(depth + 1));
            while (take(','));
            if (!take(']')) wrong();
        } else if (next() == '"') {
            value.text = string();
        } else {
            while (at_ < text_.size() && (std::string("+-.").find(text_[at_]) != std::string::npos || (text_[at_] >= '0' && text_[at_] <= '9') || (text_[at_] >= 'a' && text_[at_] <= 'z') || text_[at_] == 'E')) value.text += text_[at_++];
            if (value.text.empty()) wrong();
        }
        return value;
    }
};

// Empty for a name that is not a version.
std::vector<int> numbers(const std::string& version) {
    std::vector<int> out;
    for (std::size_t at = version.compare(0, 1, "v") == 0; at <= version.size();) {
        const auto end = std::min(version.find('.', at), version.size());
        if (end == at || end - at > 6 || version.find_first_not_of("0123456789", at) < end) return {};
        out.push_back(std::atoi(version.substr(at, end - at).c_str()));
        at = end + 1;
    }
    while (!out.empty() && out.back() == 0) out.pop_back(); // 0.9 is 0.9.0
    return out;
}

std::string lower(std::string text) {
    for (auto& c : text) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    return text;
}

bool ends_with(const std::string& name, const std::string& end) {
    const auto text = lower(name);
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

bool is_public(const Value& one) { return one["draft"].text == "false" && one["prerelease"].text == "false"; }

std::string trimmed(const std::string& text) {
    const auto from = text.find_first_not_of(" \t\r"), to = text.find_last_not_of(" \t\r");
    return from == std::string::npos ? "" : text.substr(from, to - from + 1);
}

// The words of a line of Markdown.
std::string plain(const std::string& text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        const char c = text[at];
        const auto byte = static_cast<unsigned char>(c);
        if (c == '\\' && at + 1 < text.size() && std::ispunct(static_cast<unsigned char>(text[at + 1]))) {
            out += text[++at];
        } else if (c == '`' || (c == '*' && !(at && text[at - 1] == ' ' && at + 1 < text.size() && text[at + 1] == ' '))) {
            continue;
        } else if (c == '<' && at + 1 < text.size() && (std::isalpha(static_cast<unsigned char>(text[at + 1])) || text[at + 1] == '/' || text[at + 1] == '!') && text.find('>', at) != std::string::npos) {
            at = text.find('>', at);
        } else if (c == '!' && at + 1 < text.size() && text[at + 1] == '[' && text.find(')', at) != std::string::npos) {
            at = text.find(')', at); // a picture
        } else if (c == '[' && text.find("](", at) != std::string::npos && text.find(')', text.find("](", at)) != std::string::npos) {
            const auto middle = text.find("](", at);
            out += plain(text.substr(at + 1, middle - at - 1));
            at = text.find(')', middle);
        } else if (byte >= 0xf0) {
            at += 3; // emoji
        } else if (byte >= 0xe2 && at + 2 < text.size()) {
            const unsigned code = (byte & 0xfu) << 12 | (static_cast<unsigned char>(text[at + 1]) & 0x3fu) << 6 | (static_cast<unsigned char>(text[at + 2]) & 0x3fu);
            const bool symbol = (code >= 0x2300 && code < 0x2c00) || code == 0x200d || code == 0x2139 || code == 0xfe0f;
            if (!symbol) out.append(text, at, 3);
            at += 2;
        } else {
            out += c;
        }
    }
    // What was taken out can leave two spaces.
    for (std::size_t two; (two = out.find("  ")) != std::string::npos;) out.erase(two, 1);
    return trimmed(out);
}
}

bool release::is_newer(const std::string& version, const std::string& than) {
    const auto a = numbers(version), b = numbers(than);
    return !a.empty() && !b.empty() && a > b;
}

namespace {
// The newest release that both of these accept, by its version and by the name
// of one of its files.
template <class Version, class Name>
std::optional<release::Release> find(const Value& all, Version version_fits, Name name_fits) {
    std::optional<release::Release> best;
    for (const auto& one : all.list) {
        const auto& version = one["tag_name"].text;
        if (!is_public(one) || !version_fits(version) || (best && !release::is_newer(version, best->version))) continue;
        for (const auto& asset : one["assets"].list) {
            const auto &url = asset["browser_download_url"].text, &digest = asset["digest"].text;
            if (!name_fits(asset["name"].text) || asset["state"].text != "uploaded" || url.compare(0, 8, "https://") != 0) continue;
            best = release::Release{version, url, digest.compare(0, 7, "sha256:") == 0 ? digest.substr(7) : "", std::strtoull(asset["size"].text.c_str(), nullptr, 10), {}};
            break;
        }
    }
    return best;
}
}

std::optional<release::Release> release::with_file(const std::string& json, const std::string& now, const std::string& name) {
    if (numbers(now).empty()) return {};
    return find(Reader(json).read(), [&](const auto& version) { return !numbers(version).empty() && !is_newer(version, now); }, [&](const auto& file) { return file == name; });
}

std::optional<release::Release> release::newest(const std::string& json, const std::string& now, bool windows) {
    const auto all = Reader(json).read();
    auto best = find(all, [&](const auto& version) { return is_newer(version, now); }, [&](const auto& name) { return ends_with(name, windows ? "-windows-x64.zip" : "-linux-x64.appimage"); });
    if (!best) return best;
    for (const auto& one : all.list)
        if (const auto& version = one["tag_name"].text; is_public(one) && is_newer(version, now) && !is_newer(version, best->version)) best->notes.push_back({version, one["body"].text == "null" ? "" : one["body"].text});
    std::sort(best->notes.begin(), best->notes.end(), [](const auto& a, const auto& b) { return is_newer(a.version, b.version); });
    return best;
}

std::vector<release::Line> release::whats_new(const std::string& markdown, bool italian) {
    struct Raw {
        Line line;
        int level; // of a heading
    };
    std::vector<Raw> raw;
    bool code = false, open = false; // the last line goes on
    for (std::size_t at = 0; at < markdown.size();) {
        const auto end = std::min(markdown.find('\n', at), markdown.size());
        auto text = trimmed(markdown.substr(at, end - at));
        at = end + 1;
        if (text.compare(0, 3, "```") == 0) {
            code = !code, open = false;
            continue;
        }
        if (code) continue;
        while (!text.empty() && text[0] == '>') text = trimmed(text.substr(1));
        // Rules, tables and the labels of GitHub's coloured boxes
        if (text.empty() || text[0] == '|' || text.compare(0, 2, "[!") == 0 || (text.size() >= 3 && text.find_first_not_of("-*_") == std::string::npos)) {
            open = open && text.empty() && !raw.empty() && raw.back().line.words.empty();
            continue;
        }
        if (const auto level = text.find_first_not_of('#'); level != 0 && level <= 6 && text[level] == ' ') {
            raw.push_back({{Line::heading, plain(text.substr(level))}, static_cast<int>(level)});
            open = false;
            continue;
        }
        std::size_t mark = 0;
        if (std::string("-*+").find(text[0]) != std::string::npos && (text.size() == 1 || text[1] == ' ')) mark = 1;
        else if (const auto digits = text.find_first_not_of("0123456789"); digits != 0 && digits <= 3 && text[digits] == '.' && (text.size() == digits + 1 || text[digits + 1] == ' ')) mark = digits + 1;
        const auto words = plain(text.substr(mark));
        if (mark) raw.push_back({{Line::point, words}, 0});
        else if (words.empty()) continue;
        else if (open) raw.back().line.words += (raw.back().line.words.empty() ? "" : " ") + words;
        else raw.push_back({{Line::text, words}, 0});
        open = true;
    }

    // Our texts have the Italian part first and then a heading "English".
    const auto is_heading = [](const Raw& one, const std::vector<std::string>& starts) {
        return one.level && std::any_of(starts.begin(), starts.end(), [&](const auto& start) { return lower(one.line.words).compare(0, start.size(), start) == 0; });
    };
    auto from = raw.begin(), to = raw.end();
    if (const auto english = std::find_if(from, to, [&](const Raw& one) { return is_heading(one, {"english"}); }); english != to) italian ? to = english : from = english + 1;
    // Only what is new, when a heading says so; not how to install.
    if (const auto news = std::find_if(from, to, [&](const Raw& one) { return is_heading(one, {"novit", "modifiche", "what's new", "what’s new", "what's changed", "changelog", "changes"}); }); news != to) {
        from = news + 1;
        to = std::find_if(from, to, [&](const Raw& one) { return one.level && one.level <= news->level; });
    }
    std::vector<Line> lines;
    for (; from != to; ++from)
        if (!from->line.words.empty()) lines.push_back(from->line);
    return lines;
}

std::vector<std::uint8_t> release::unzip(const std::vector<std::uint8_t>& zip, const std::string& name) {
    const auto damaged = [] { return std::runtime_error("zip"); };
    const auto number = [&](std::size_t at, int size) {
        if (at > zip.size() || zip.size() - at < static_cast<std::size_t>(size)) throw damaged();
        std::size_t value = 0;
        for (int i = size; i--;) value = value << 8 | zip[at + static_cast<std::size_t>(i)];
        return value;
    };
    // The list of the files is at the end, and where it is comes after it.
    std::size_t end = zip.size() < 22 ? throw damaged() : zip.size() - 22;
    while (number(end, 4) != 0x06054b50)
        if (!end--) throw damaged();
    std::size_t at = number(end + 16, 4);
    for (auto count = number(end + 10, 2); count--;) {
        if (number(at, 4) != 0x02014b50) throw damaged();
        const auto length = number(at + 28, 2);
        number(at + 46, 0);
        if (zip.size() - (at + 46) < length) throw damaged();
        if (std::string(zip.begin() + static_cast<std::ptrdiff_t>(at + 46), zip.begin() + static_cast<std::ptrdiff_t>(at + 46 + length)) != name) {
            at += 46 + length + number(at + 30, 2) + number(at + 32, 2);
            continue;
        }
        const auto method = number(at + 10, 2), packed = number(at + 20, 4), size = number(at + 24, 4), header = number(at + 42, 4);
        const auto data = header + 30 + number(header + 26, 2) + number(header + 28, 2);
        if (data > zip.size() || zip.size() - data < packed || size > 1u << 30 || packed > 1u << 30) throw damaged();
        const auto* from = zip.data() + data;
        if (method == 0 && packed == size) return {from, from + size};
        std::vector<std::uint8_t> out(size);
        if (method != 8 || stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(out.data()), static_cast<int>(size), reinterpret_cast<const char*>(from), static_cast<int>(packed)) != static_cast<int>(size)) throw damaged();
        return out;
    }
    throw damaged();
}
