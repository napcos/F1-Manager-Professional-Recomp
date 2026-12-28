#pragma once
#include <cctype>
#include <cstdint>
#include <istream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace recomp {
// Read-only access to the files of an ISO 9660 image with one data track.
// Paths use DOS conventions: either slash, any case, no version suffix.
class Disc {
public:
    struct File {
        std::uint64_t offset = 0;
        std::uint32_t size = 0;
    };

    // The stream must stay open while the disc is in use.
    explicit Disc(std::istream& input) : input_(input) {
        input_.seekg(0, std::ios::end);
        const auto end = input_.tellg();
        if (end <= 0) throw std::runtime_error("Cannot read the ISO image");
        length_ = static_cast<std::uint64_t>(end);
        const auto descriptor = read_all({16 * block, static_cast<std::uint32_t>(block)});
        if (descriptor[0] != 1 || std::string(descriptor.begin() + 1, descriptor.begin() + 6) != "CD001" ||
            descriptor[128] != 0 || descriptor[129] != 8)
            throw std::runtime_error("Not an ISO 9660 image with 2048-byte sectors");
        list(extent(descriptor.data() + 156), "", 0);
    }

    std::uint32_t sectors() const { return static_cast<std::uint32_t>(length_ / block); }
    const std::map<std::string, File>& files() const { return files_; }

    const File* find(const std::string& path) const {
        const auto it = files_.find(normalize(path));
        return it == files_.end() ? nullptr : &it->second;
    }

    // Reads up to size bytes; returns fewer only at the end of the file.
    std::uint32_t read(const File& file, std::uint32_t position, void* out, std::uint32_t size) {
        if (position >= file.size) return 0;
        if (size > file.size - position) size = file.size - position;
        input_.clear();
        input_.seekg(static_cast<std::streamoff>(file.offset + position));
        if (!input_.read(static_cast<char*>(out), size)) throw std::runtime_error("Short read from the ISO image");
        return size;
    }

    static std::string normalize(const std::string& path) {
        std::string out;
        for (const char c : path) {
            if (c == '\\' || c == '/') {
                if (!out.empty() && out.back() != '/') out += '/';
            } else {
                out += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
        }
        return out;
    }

private:
    static constexpr std::uint64_t block = 2048;
    std::istream& input_;
    std::uint64_t length_ = 0;
    std::map<std::string, File> files_;

    static std::uint32_t le32(const std::uint8_t* p) {
        return p[0] | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
    }
    File extent(const std::uint8_t* record) const {
        const File file{(std::uint64_t(le32(record + 2)) + record[1]) * block, le32(record + 10)};
        if (file.offset > length_ || file.size > length_ - file.offset) throw std::runtime_error("Invalid ISO extent");
        return file;
    }
    std::vector<std::uint8_t> read_all(const File& file) {
        if (file.offset > length_ || file.size > length_ - file.offset || file.size > 16u * 1024 * 1024)
            throw std::runtime_error("Invalid ISO directory");
        std::vector<std::uint8_t> bytes(file.size);
        read(file, 0, bytes.data(), file.size);
        return bytes;
    }
    void list(const File& directory, const std::string& prefix, int depth) {
        if (depth > 8) throw std::runtime_error("ISO directories nested too deeply");
        const auto bytes = read_all(directory);
        for (std::size_t i = 0; i < bytes.size();) {
            const auto* p = bytes.data() + i;
            if (!*p) {
                i += block - i % block;
                continue;
            }
            if (*p < 34 || *p > bytes.size() - i || p[32] > *p - 33) throw std::runtime_error("Invalid ISO record");
            i += *p;
            std::string name(reinterpret_cast<const char*>(p + 33), p[32]);
            if (name.size() == 1 && name[0] <= 1) continue; // "." and ".."
            name = normalize(prefix + name.substr(0, name.find(';')));
            if (p[25] & 2) list(extent(p), name + "/", depth + 1);
            else files_[name] = extent(p);
        }
    }
};
}
