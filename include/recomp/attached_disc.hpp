#pragma once
#include <cstdint>
#include <cstring>
#include <istream>
#include <ostream>

namespace recomp {
// The built program carries the game's disc image after its own code:
//   program | ISO image | length of the image, 8 bytes | mark, 8 bytes
struct AttachedDisc {
    static constexpr char mark[9] = "F1-DISC\x1a";

    std::uint64_t offset = 0;
    std::uint64_t length = 0; // 0: there is none

    static AttachedDisc find(std::istream& program) {
        std::uint8_t tail[16];
        program.clear();
        program.seekg(0, std::ios::end);
        const auto end = static_cast<std::int64_t>(program.tellg());
        if (end < 16 || !program.seekg(end - 16) || !program.read(reinterpret_cast<char*>(tail), 16)) return {};
        if (std::memcmp(tail + 8, mark, 8) != 0) return {};
        std::uint64_t length = 0;
        for (int i = 7; i >= 0; --i) length = length << 8 | tail[i];
        if (length > static_cast<std::uint64_t>(end - 16)) return {};
        return {static_cast<std::uint64_t>(end - 16) - length, length};
    }

    static void write_tail(std::ostream& program, std::uint64_t length) {
        for (int i = 0; i < 8; ++i) program.put(static_cast<char>(length >> 8 * i));
        program.write(mark, 8);
    }
};
}
