#include "release.hpp"

#include <algorithm>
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
                // Only descriptions have these, which nobody reads here.
                if (text_.size() - at_ < 4) wrong();
                at_ += 4;
                out += '?';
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

bool ends_with(std::string text, const std::string& end) {
    for (auto& c : text) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}
}

bool release::is_newer(const std::string& version, const std::string& than) {
    const auto a = numbers(version), b = numbers(than);
    return !a.empty() && !b.empty() && a > b;
}

std::optional<release::Release> release::newest(const std::string& json, const std::string& now, bool windows) {
    std::optional<Release> best;
    for (const auto& one : Reader(json).read().list) {
        const auto& version = one["tag_name"].text;
        if (one["draft"].text != "false" || one["prerelease"].text != "false" || !is_newer(version, best ? best->version : now)) continue;
        for (const auto& asset : one["assets"].list) {
            const auto &name = asset["name"].text, &url = asset["browser_download_url"].text, &digest = asset["digest"].text;
            if (!ends_with(name, windows ? "-windows-x64.zip" : "-linux-x64.appimage") || asset["state"].text != "uploaded" || url.compare(0, 8, "https://") != 0) continue;
            best = Release{version, url, digest.compare(0, 7, "sha256:") == 0 ? digest.substr(7) : "", std::strtoull(asset["size"].text.c_str(), nullptr, 10)};
            break;
        }
    }
    return best;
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
