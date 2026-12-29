// Writes large pictures as the editor of the launcher does, and checks how the
// game puts them in the place of its own images.
#include "large_pictures.hpp"
#include "sprites.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
namespace {
int failures = 0;
void check(bool good, const char* what) {
    if (!good) std::printf("wrong: %s\n", what), ++failures;
}

constexpr int width = 20, height = 20, x = 100, y = 48;
using Numbers = std::vector<std::uint8_t>;

const std::uint8_t* at(const SpriteLayer& layer, int right, int down) {
    return &layer.pixels()[static_cast<std::size_t>(((y + down) * 4 + 1) * SpriteLayer::width + (x + right + SpriteLayer::wing) * 4 + 1) * 4];
}
bool is(const std::uint8_t* pixel, int red, int green, int blue, int cover) {
    const int wanted[] = {red, green, blue, cover};
    for (int c = 0; c < 4; ++c)
        if (std::abs(pixel[c] - wanted[c]) > 3) return false;
    return true;
}

void run(const fs::path& folder) {
    // The left half has colour 5, the right one nothing.
    Numbers image(width * height);
    for (int i = 0; i < width * height; ++i) image[static_cast<std::size_t>(i)] = i % width < width / 2 ? 5 : 0;
    editor::Palette colours{};
    colours[5] = {200, 100, 48};
    editor::Picture large(width * 4, height * 4);
    for (std::size_t i = 0; i < large.pixels.size(); ++i) large.pixels[i] = std::uint8_t(i % 4 == 0 ? 10 : i % 4 == 1 ? 220 : i % 4 == 2 ? 130 : 255);

    editor::LargePictures pictures(folder);
    pictures.set("prova-1", {editor::LargePictures::entry(image.data(), width, height, colours, large)});
    check(pictures.find("prova-1", image.data(), width, height).has_value() && !fs::exists(folder), "a picture before saving");
    pictures.save();
    const auto again = editor::LargePictures(folder).find("prova-1", image.data(), width, height);
    check(again && again->width == width * 4 && again->pixels == large.pixels, "a picture after saving");
    auto other = image;
    other[3] = 7;
    check(!editor::LargePictures(folder).find("prova-1", other.data(), width, height) && !pictures.find("prova-2", image.data(), width, height), "only for its own image");
    std::ofstream(folder / "rotto.dat", std::ios::binary) << "nothing useful";

    const auto art = std::make_shared<SpriteArt>(folder / "none", folder);
    const auto checksum = SpriteArt::checksum(width, height, false, image);
    check(art->find(checksum) && art->find(SpriteArt::checksum(width, height, true, image)), "the game finds it, however it draws the image");
    if (!art->find(checksum)) return;

    auto sprite = std::make_shared<Sprite>();
    sprite->checksum = checksum, sprite->width = width, sprite->height = height, sprite->pixels = image, sprite->looks = art->find(checksum);
    for (std::uint32_t row = 0; row < height; ++row) sprite->borders.insert(sprite->borders.end(), {row * width + width / 2 - 1, row * width + width / 2});
    const auto drawn = std::make_shared<std::vector<DrawnSprite>>();
    drawn->push_back({sprite, std::make_shared<const Numbers>(image.size(), std::uint8_t{9}), x, y, -1, 1});

    const auto picture = [&] {
        Numbers numbers(640 * 480, 9);
        for (int v = 0; v < height; ++v)
            for (int u = 0; u < width; ++u)
                if (const auto p = image[static_cast<std::size_t>(v * width + u)]) numbers[static_cast<std::size_t>((y + v) * 640 + x + u)] = p;
        return numbers;
    };
    std::vector<std::uint8_t> palette(768);
    for (std::size_t c = 0; c < 3; ++c) palette[5 * 3 + c] = static_cast<std::uint8_t>(colours[5][c] * 63 / 255);

    SpriteLayer layer(art);
    auto numbers = picture();
    layer.look(numbers, palette.data(), {}, drawn);
    check(numbers == Numbers(640 * 480, 9), "what was behind the image is back");
    check(layer.any() && is(at(layer, 2, 2), 10, 220, 130, 255) && is(at(layer, 17, 5), 10, 220, 130, 255), "the large picture, also where the image has nothing");
    check(is(at(layer, 30, 5), 0, 0, 0, 0) && is(at(layer, 2, 28), 0, 0, 0, 0), "nothing around it");

    numbers = picture();
    layer.look(numbers, palette.data(), {}, drawn);
    check(std::count(layer.changed().begin(), layer.changed().end(), 1) == 0, "nothing to draw again");

    // While the picture fades out.
    auto dark = palette;
    for (auto& c : dark) c /= 2;
    numbers = picture();
    layer.look(numbers, dark.data(), {}, drawn);
    check(is(at(layer, 2, 2), 5, 108, 64, 255), "darker");
    // With a palette that it is not made for.
    auto wrong = palette;
    wrong[15] = 5, wrong[16] = 60, wrong[17] = 60;
    numbers = picture();
    layer.look(numbers, wrong.data(), {}, drawn);
    check(is(at(layer, 2, 2), 10, 220, 130, 255), "the player's pictures with any palette");

    // Something else is in front of the upper part.
    numbers = picture();
    for (int v = 0; v < 3; ++v) std::fill_n(numbers.begin() + (y + v) * 640 + x, width, std::uint8_t{77});
    layer.look(numbers, palette.data(), {}, drawn);
    check(numbers[static_cast<std::size_t>((y + 1) * 640 + x + 2)] == 77 && is(at(layer, 2, 1), 0, 0, 0, 0) && is(at(layer, 2, 6), 10, 220, 130, 255), "partly covered");
    // It is gone.
    numbers.assign(640 * 480, 9);
    layer.look(numbers, palette.data(), {}, drawn);
    check(!layer.any() && is(at(layer, 2, 6), 0, 0, 0, 0), "gone");

    pictures.remove("prova-1");
    check(!pictures.find("prova-1", image.data(), width, height), "a removed picture");
    pictures.save();
    check(!fs::exists(folder / "prova-1.dat") && !SpriteArt(folder / "none", folder).find(checksum), "a removed file");
    pictures.remove_all();
    check(fs::is_empty(folder), "no files left");
}
}

int main() {
    const auto folder = fs::temp_directory_path() / "f1-sprites-test";
    fs::remove_all(folder);
    try {
        run(folder);
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    fs::remove_all(folder);
    if (!failures) std::puts("sprites: ok");
    return failures;
}
