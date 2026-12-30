#include "films.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {
constexpr int frames = 40;
std::vector<std::uint8_t> numbers(64000), palette(768);

void check(bool right, const std::string& what) {
    if (right) return;
    std::fprintf(stderr, "Wrong: %s\n", what.c_str());
    std::exit(1);
}
films::Picture show(int film, int frame) {
    std::fill(numbers.begin(), numbers.end(), static_cast<std::uint8_t>(frame));
    std::fill(palette.begin(), palette.end(), static_cast<std::uint8_t>(film));
    return films::find(numbers.data(), palette.data());
}
std::uint32_t sum(const films::Picture& picture) {
    std::uint32_t total = 0;
    for (int i = 0; i < picture.width * picture.height * 3; ++i) total = total * 31 + picture.pixels[i];
    return total;
}
}

int main(int, char** arguments) {
    const std::string folder = arguments[1];
    std::vector<std::uint32_t> expected(frames * 2);
    std::ifstream in(folder + "/expected.txt");
    for (auto& value : expected) in >> value;
    check(static_cast<bool>(in), "expected.txt");

    films::start(folder + "/missing.dat");
    check(!show(0, 0).pixels, "a picture without a file");
    films::start(folder + "/expected.txt");
    check(!show(0, 0).pixels, "a picture of another file");

    films::start(folder + "/sample.dat");
    check(!show(5, 0).pixels, "a picture for something unknown");
    // The game draws a frame more than once. A late one comes with a later call.
    const auto right = [&](int film, int frame) {
        for (int tries = 0; tries < 500; ++tries) {
            const auto picture = show(film, frame);
            check(!picture.pixels || (picture.width == 128 && picture.height == 72), "size");
            if (picture.pixels && sum(picture) == expected[static_cast<std::size_t>(film * frames + frame)]) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        check(false, "film " + std::to_string(film) + ", frame " + std::to_string(frame));
    };
    films::opened("C:\\MOVIE\\film0.mov");
    for (int frame = 0; frame < frames; ++frame) right(0, frame);
    films::opened("D:/MOVIE/FILM1.MOV");
    for (int frame = 0; frame < 9; ++frame) right(1, frame);
    // As after loading a saved game: anywhere, forwards and backwards.
    for (const int frame : {33, 12, 13, 39, 0, 39, 38}) right(1, frame);
    right(0, 21);

    // Something in between shows the last frame a little longer, not for ever.
    check(show(5, 0).pixels, "no picture between two frames");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    check(!show(5, 0).pixels, "a film that does not end");
    right(0, 22);
    std::puts("Films: all right");
}
