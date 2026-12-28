// Writes a tiny DOS LE program for the end-to-end conversion test. It is
// assembled by hand here, so no game file is needed.
#include <cstdint>
#include <fstream>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    constexpr unsigned le = 0x80, page = 4096, data = 0x1000;
    std::vector<std::uint8_t> b(data + 2 * page);
    auto put = [&](unsigned at, std::uint32_t v) {
        for (unsigned i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    b[0] = 'M'; b[1] = 'Z'; b[0x18] = 0x40; put(0x3c, le);
    b[le] = 'L'; b[le + 1] = 'E';
    const unsigned objects = 0xc4, map = objects + 48, pages = map + 8, fixups = pages + 12;
    const std::uint32_t header[][2] = {
        {0x14, 2}, {0x18, 1}, {0x1c, 0}, {0x20, 2}, {0x24, 256}, {0x28, page}, {0x2c, page},
        {0x40, objects}, {0x44, 2}, {0x48, map}, {0x68, pages}, {0x6c, fixups}, {0x80, data}};
    for (const auto& f : header) put(le + f[0], f[1]);
    const std::uint32_t table[] = {64, 0x10000, 0x2045, 1, 1, 0, 256, 0x20000, 0x2043, 2, 1, 0};
    for (unsigned i = 0; i < 12; ++i) put(le + objects + 4 * i, table[i]);
    b[le + map + 2] = 1; b[le + map + 6] = 2;
    put(le + pages, 0); put(le + pages + 4, 9); put(le + pages + 8, 9);
    // 32-bit offset at code byte 1 refers to object 2, offset 16.
    const std::uint8_t fixup[] = {7, 0x10, 1, 0, 2, 16, 0, 0, 0};
    for (unsigned i = 0; i < 9; ++i) b[le + fixups + i] = fixup[i];
    const std::uint8_t code[] = {
        0xa1, 0, 0, 0, 0,             // mov eax,[value]
        0xe8, 1, 0, 0, 0,             // call triple
        0xc3,                         // ret
        0x6b, 0xc0, 3,                // triple: imul eax,eax,3
        0xb9, 5, 0, 0, 0,             // mov ecx,5
        0x01, 0xc8, 0xe2, 0xfc,       // again: add eax,ecx / loop again
        0x75, 1, 0x90, 0xc3};         // jnz done / nop / done: ret
    for (unsigned i = 0; i < sizeof code; ++i) b[data + i] = code[i];
    put(data + page + 16, 29);
    std::ofstream out(argv[1], std::ios::binary);
    out.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    return out ? 0 : 1;
}
