#include "stretch.hpp"

#include <cstdio>
#include <cstdlib>

namespace {
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(1);
}
}

int main() {
    // Two rows of three pixels, each row padded to 12 bytes.
    const std::uint8_t picture[24] = {0, 0, 0, 100, 0, 0, 200, 0, 0, 9, 9, 9, 0, 0, 40, 100, 0, 40, 200, 0, 40, 9, 9, 9};
    Stretcher stretcher;

    const auto same = stretcher.run(picture, 3, 2, 3, 2);
    check(same == std::vector<std::uint32_t>{0, 100, 200, 0x280000, 0x280000 + 100, 0x280000 + 200}, "same size keeps every pixel");

    const auto large = stretcher.run(picture, 3, 2, 6, 4);
    check(large.size() == 24, "size of the result");
    check(large.front() == 0 && large.back() == 0x280000 + 200, "corners keep their colour");
    check((large[1] & 0xff) == 25 && (large[2] & 0xff) == 75, "columns are blended");
    check(large[6] >> 16 == 10 && large[12] >> 16 == 30, "rows are blended");

    check(stretcher.run(picture, 3, 2, 1, 1).front() == 0x140000 + 100, "smaller size");
    check(stretcher.run(picture, 3, 2, 0, 0).empty(), "minimised window");
}
