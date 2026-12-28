// Puts a disc image at the end of a program: attach-disc <program> <iso>
#include "recomp/attached_disc.hpp"

#include <cstdio>
#include <fstream>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "Usage: attach-disc <program> <iso>\n");
        return 2;
    }
    std::fstream program(argv[1], std::ios::binary | std::ios::in | std::ios::out);
    std::ifstream image(argv[2], std::ios::binary);
    if (!program || !image) {
        std::fprintf(stderr, "Cannot open %s\n", program ? argv[2] : argv[1]);
        return 1;
    }
    if (recomp::AttachedDisc::find(program).length) {
        std::fprintf(stderr, "%s already has a disc image\n", argv[1]);
        return 1;
    }
    program.clear();
    program.seekp(0, std::ios::end);
    std::vector<char> buffer(1 << 20);
    std::uint64_t length = 0;
    while (image.read(buffer.data(), static_cast<std::streamsize>(buffer.size())), image.gcount() > 0) {
        program.write(buffer.data(), image.gcount());
        length += static_cast<std::uint64_t>(image.gcount());
    }
    recomp::AttachedDisc::write_tail(program, length);
    if (!length || image.bad() || !program.flush()) {
        std::fprintf(stderr, "Cannot copy the disc image\n");
        return 1;
    }
}
