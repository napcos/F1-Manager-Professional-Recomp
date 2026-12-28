#pragma once
#include <cstdint>
#include <cstring>
#include <istream>
#include <ostream>

namespace recomp {
// The finished game is one file: the runtime, and after it the converted game
// and the disc image. Each of these two is an attachment:
//   contents | length of the contents, 8 bytes | mark, 8 bytes
struct Attachment {
    static constexpr char game[9] = "F1-GAME\x1a";
    static constexpr char disc[9] = "F1-DISC\x1a";

    std::uint64_t offset = 0;
    std::uint64_t length = 0; // 0: there is none

    // Looks for one at the end of the program, or for one that ends where
    // another begins.
    static Attachment find(std::istream& program, const char* mark, std::uint64_t end = 0) {
        std::uint8_t tail[16];
        program.clear();
        if (!end) {
            program.seekg(0, std::ios::end);
            const auto size = static_cast<std::int64_t>(program.tellg());
            end = size < 0 ? 0 : static_cast<std::uint64_t>(size);
        }
        if (end < 16 || !program.seekg(static_cast<std::streamoff>(end - 16)) || !program.read(reinterpret_cast<char*>(tail), 16)) return {};
        if (std::memcmp(tail + 8, mark, 8) != 0) return {};
        std::uint64_t length = 0;
        for (int i = 7; i >= 0; --i) length = length << 8 | tail[i];
        if (length > end - 16) return {};
        return {end - 16 - length, length};
    }

    static void write_tail(std::ostream& program, const char* mark, std::uint64_t length) {
        for (int i = 0; i < 8; ++i) program.put(static_cast<char>(length >> 8 * i));
        program.write(mark, 8);
    }
};
}
