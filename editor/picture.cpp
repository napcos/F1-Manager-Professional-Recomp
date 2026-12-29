#include "picture.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBI_NO_PSD
#define STBI_NO_HDR
#define STBI_NO_PIC
#define STBI_NO_PNM
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

using recomp::tr;
namespace editor {
Picture decode_picture(const Bytes& file) {
    int width = 0, height = 0, channels = 0;
    const auto size = static_cast<int>(std::min<std::size_t>(file.size(), 256u << 20));
    if (!stbi_info_from_memory(file.data(), size, &width, &height, &channels))
        throw std::runtime_error(tr("Non riesco a leggere questa immagine. Usa un file PNG, JPG o BMP", "Cannot read this picture. Use a PNG, JPG or BMP file"));
    if (static_cast<std::int64_t>(width) * height > 64'000'000) throw std::runtime_error(tr("L'immagine è troppo grande: al massimo 64 megapixel", "The picture is too large: at most 64 megapixels"));
    const std::unique_ptr<stbi_uc, void (*)(void*)> decoded(stbi_load_from_memory(file.data(), size, &width, &height, &channels, 4), stbi_image_free);
    if (!decoded) throw std::runtime_error(tr("L'immagine è danneggiata", "The picture is damaged"));
    Picture picture(width, height);
    std::copy_n(decoded.get(), picture.pixels.size(), picture.pixels.begin());
    return picture;
}

Bytes encode_png(const Picture& picture) {
    Bytes out;
    const auto add = [](void* to, void* data, int size) {
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        static_cast<Bytes*>(to)->insert(static_cast<Bytes*>(to)->end(), bytes, bytes + size);
    };
    if (!stbi_write_png_to_func(add, &out, picture.width, picture.height, 4, picture.pixels.data(), picture.width * 4)) throw std::bad_alloc();
    return out;
}

namespace {
struct Taps {
    int first;
    std::vector<float> weights;
};
std::vector<Taps> taps(int from, int to) {
    std::vector<Taps> all(static_cast<std::size_t>(to));
    const double size = static_cast<double>(from) / to, reach = std::max(size, 1.0);
    for (int i = 0; i < to; ++i) {
        const double centre = (i + 0.5) * size - 0.5;
        auto& t = all[static_cast<std::size_t>(i)];
        t.first = std::clamp(static_cast<int>(std::ceil(centre - reach)), 0, from - 1);
        const int last = std::clamp(static_cast<int>(std::floor(centre + reach)), t.first, from - 1);
        float total = 0;
        for (int at = t.first; at <= last; ++at) t.weights.push_back(static_cast<float>(std::max(1e-6, 1 - std::fabs(at - centre) / reach))), total += t.weights.back();
        for (auto& weight : t.weights) weight /= total;
    }
    return all;
}
}

Picture resized(const Picture& picture, int width, int height) {
    if (picture.width == width && picture.height == height) return picture;
    const auto columns = taps(picture.width, width), rows = taps(picture.height, height);
    // Colours count as much as they are opaque.
    std::vector<float> across(static_cast<std::size_t>(width) * static_cast<std::size_t>(picture.height) * 4);
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto& t = columns[static_cast<std::size_t>(x)];
            auto* to = &across[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
            for (std::size_t k = 0; k < t.weights.size(); ++k) {
                const auto* from = picture.at(t.first + static_cast<int>(k), y);
                const float weight = t.weights[k] * static_cast<float>(from[3]) / 255;
                for (int c = 0; c < 3; ++c) to[c] += weight * static_cast<float>(from[c]);
                to[3] += weight;
            }
        }
    }
    Picture out(width, height);
    for (int y = 0; y < height; ++y) {
        const auto& t = rows[static_cast<std::size_t>(y)];
        for (int x = 0; x < width; ++x) {
            float sum[4] = {};
            for (std::size_t k = 0; k < t.weights.size(); ++k) {
                const auto* from = &across[((static_cast<std::size_t>(t.first) + k) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
                for (int c = 0; c < 4; ++c) sum[c] += t.weights[k] * from[c];
            }
            auto* to = out.at(x, y);
            for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(std::clamp(sum[3] > 0 ? sum[c] / sum[3] + 0.5f : 0.f, 0.f, 255.f));
            to[3] = static_cast<std::uint8_t>(std::clamp(sum[3] * 255 + 0.5f, 0.f, 255.f));
        }
    }
    return out;
}

Picture halved(const Picture& picture) {
    Picture out(picture.width / 2, picture.height / 2);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const auto *above = picture.at(x * 2, y * 2), *below = picture.at(x * 2, y * 2 + 1);
            auto* to = out.at(x, y);
            const int opaque = above[3] + above[7] + below[3] + below[7];
            for (int c = 0; c < 3 && opaque; ++c)
                to[c] = static_cast<std::uint8_t>((above[c] * above[3] + above[c + 4] * above[7] + below[c] * below[3] + below[c + 4] * below[7] + opaque / 2) / opaque);
            to[3] = static_cast<std::uint8_t>((opaque + 2) / 4);
        }
    return out;
}

namespace {
Picture part(const Picture& picture, int left, int top, int width, int height) {
    Picture out(width, height);
    for (int y = 0; y < height; ++y) std::copy_n(picture.at(left, top + y), static_cast<std::size_t>(width) * 4, out.at(0, y));
    return out;
}
}

Picture cropped(const Picture& picture, double shape, double up) {
    int width = picture.width, height = picture.height;
    if (width > height * shape) width = std::max(1, static_cast<int>(std::lround(height * shape)));
    else height = std::max(1, static_cast<int>(std::lround(width / shape)));
    width = std::min(width, picture.width), height = std::min(height, picture.height);
    return part(picture, (picture.width - width) / 2, static_cast<int>((picture.height - height) * up), width, height);
}

Picture trimmed(const Picture& picture) {
    int left = picture.width, top = picture.height, right = 0, bottom = 0;
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x)
            if (picture.at(x, y)[3] >= 16) left = std::min(left, x), right = std::max(right, x + 1), top = std::min(top, y), bottom = std::max(bottom, y + 1);
    return right > left ? part(picture, left, top, right - left, bottom - top) : picture;
}

Picture without_background(const Picture& picture) {
    const int width = picture.width, height = picture.height;
    if (width < 3 || height < 3) return picture;
    for (std::size_t i = 3; i < picture.pixels.size(); i += 4)
        if (picture.pixels[i] < 250) return picture;
    const auto darkest = [](const std::uint8_t* p) { return static_cast<int>(std::min({p[0], p[1], p[2]})); };
    const auto light_grey = [&](const std::uint8_t* p) { return darkest(p) >= 180 && std::max({p[0], p[1], p[2]}) - darkest(p) <= 12; };
    int all = 0, light = 0, limit = 255;
    std::vector<std::pair<int, int>> next;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; x += y % (height - 1) ? width - 1 : 1) {
            ++all;
            if (!light_grey(picture.at(x, y))) continue;
            ++light, limit = std::min(limit, darkest(picture.at(x, y)));
            next.emplace_back(x, y);
        }
    // Logos may touch the edge, those with round corners almost everywhere.
    const bool corners = light_grey(picture.at(0, 0)) && light_grey(picture.at(width - 1, 0)) && light_grey(picture.at(0, height - 1)) && light_grey(picture.at(width - 1, height - 1));
    if (!corners && light < all / 2) return picture;
    limit = std::max(180, limit - 8);

    // From the edge through everything that looks like it.
    Picture out = picture;
    const auto place = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x); };
    std::vector<bool> outside(place(0, height));
    for (const auto& [x, y] : next) outside[place(x, y)] = true;
    while (!next.empty()) {
        const auto [x, y] = next.back();
        next.pop_back();
        out.at(x, y)[3] = 0;
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            const int to_x = x + dx, to_y = y + dy;
            if (to_x < 0 || to_y < 0 || to_x >= width || to_y >= height || outside[place(to_x, to_y)]) continue;
            const auto* p = picture.at(to_x, to_y);
            if (!light_grey(p) || darkest(p) < limit) continue;
            outside[place(to_x, to_y)] = true;
            next.emplace_back(to_x, to_y);
        }
    }
    if (std::find(outside.begin(), outside.end(), false) == outside.end()) return picture;
    // The holes of letters are empty too. White in something as large as a sign,
    // in a box or in many places is a part of the logo.
    struct Part {
        int left, top, right, bottom, area = 0, neighbour = -1;
        std::vector<int> holes;
    };
    std::vector<Part> parts;
    std::vector<int> part_at(outside.size(), -1);
    const auto white = [&](int x, int y) { return light_grey(picture.at(x, y)) && darkest(picture.at(x, y)) >= limit; };
    int shown[4] = {width, height, 0, 0};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            if (outside[place(x, y)] || part_at[place(x, y)] >= 0) continue;
            const int number = static_cast<int>(parts.size());
            const bool hole = white(x, y);
            Part part{x, y, x, y, 0, -1, {}};
            next.assign(1, {x, y});
            part_at[place(x, y)] = number;
            while (!next.empty()) {
                const auto [px, py] = next.back();
                next.pop_back();
                ++part.area;
                part.left = std::min(part.left, px), part.top = std::min(part.top, py), part.right = std::max(part.right, px), part.bottom = std::max(part.bottom, py);
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int to_x = px + dx, to_y = py + dy;
                        if (to_x < 0 || to_y < 0 || to_x >= width || to_y >= height || outside[place(to_x, to_y)] || (hole && dx && dy)) continue;
                        auto& there = part_at[place(to_x, to_y)];
                        if (white(to_x, to_y) != hole) {
                            if (hole && there >= 0) part.neighbour = there; // it was found first, being further up
                        } else if (there < 0) {
                            there = number;
                            next.emplace_back(to_x, to_y);
                        }
                    }
            }
            if (hole && part.neighbour >= 0) parts[static_cast<std::size_t>(part.neighbour)].holes.push_back(number);
            shown[0] = std::min(shown[0], part.left), shown[1] = std::min(shown[1], part.top), shown[2] = std::max(shown[2], part.right), shown[3] = std::max(shown[3], part.bottom);
            parts.push_back(std::move(part));
        }
    const double shown_area = (shown[2] - shown[0] + 1.0) * (shown[3] - shown[1] + 1.0);
    std::vector<bool> empty(parts.size());
    for (const auto& part : parts) {
        const double room = (part.right - part.left + 1.0) * (part.bottom - part.top + 1.0);
        double area = part.area;
        for (const int hole : part.holes) area += parts[static_cast<std::size_t>(hole)].area;
        if (part.holes.size() > 2 || room > shown_area * 0.35 || area > room * 0.92) continue;
        for (const int hole : part.holes) empty[static_cast<std::size_t>(hole)] = true;
    }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (const int part = part_at[place(x, y)]; part >= 0 && empty[static_cast<std::size_t>(part)]) outside[place(x, y)] = true, out.at(x, y)[3] = 0;

    // At its edge the picture is mixed with white, which must not stay as a rim.
    constexpr int around = 2;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            if (outside[place(x, y)]) continue;
            bool edge = false;
            int full = 255;
            for (int j = std::max(0, y - around); j <= std::min(height - 1, y + around); ++j)
                for (int i = std::max(0, x - around); i <= std::min(width - 1, x + around); ++i) {
                    if (outside[place(i, j)]) edge = true;
                    else full = std::min(full, darkest(picture.at(i, j)));
                }
            if (!edge || full >= 250) continue;
            auto* to = out.at(x, y);
            const double opaque = std::clamp((255.0 - darkest(to)) / (255 - full), 0.02, 1.0);
            for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(std::clamp(255 - (255 - to[c]) / opaque, 0.0, 255.0));
            to[3] = static_cast<std::uint8_t>(opaque * 255 + 0.5);
        }
    return out;
}

Picture flattened(const Picture& picture) {
    auto out = picture;
    for (std::size_t i = 0; i < out.pixels.size(); i += 4) {
        const int opaque = out.pixels[i + 3];
        for (std::size_t c = 0; c < 3; ++c) out.pixels[i + c] = static_cast<std::uint8_t>((out.pixels[i + c] * opaque + 255 * (255 - opaque)) / 255);
        out.pixels[i + 3] = 255;
    }
    return out;
}

Picture filled(const Picture& picture) {
    if (picture.pixels.empty()) return {};
    // From very coarse to fine, each behind the next.
    auto behind = flattened(resized(picture, 1, 1));
    const auto add = [&](const Picture& finer) {
        auto out = resized(behind, finer.width, finer.height);
        for (std::size_t i = 0; i < out.pixels.size(); i += 4) {
            const int opaque = finer.pixels[i + 3];
            for (std::size_t c = 0; c < 3; ++c) out.pixels[i + c] = static_cast<std::uint8_t>((finer.pixels[i + c] * opaque + out.pixels[i + c] * (255 - opaque)) / 255);
            out.pixels[i + 3] = 255;
        }
        behind = std::move(out);
    };
    for (int part = 256; part > 1; part /= 4)
        if (picture.width > part && picture.height > part) add(resized(picture, picture.width / part, picture.height / part));
    add(picture);
    return behind;
}

Picture padded(const Picture& picture, double narrowest, double widest) {
    const int width = std::max(picture.width, static_cast<int>(std::lround(picture.height * narrowest)));
    const int height = std::max(picture.height, static_cast<int>(std::lround(picture.width / widest)));
    Picture out(width, height);
    const int left = (width - picture.width) / 2, top = (height - picture.height) / 2;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            std::copy_n(picture.at(std::clamp(x - left, 0, picture.width - 1), std::clamp(y - top, 0, picture.height - 1)), 4, out.at(x, y));
    return out;
}

std::vector<std::uint8_t> to_palette(const Picture& picture, const Palette& palette, const Colours& usable, double light) {
    const auto width = static_cast<std::size_t>(picture.width);
    std::vector<std::uint8_t> out(width * static_cast<std::size_t>(picture.height));
    // Floyd and Steinberg: what a pixel is off goes to those around it.
    std::vector<float> now((width + 2) * 3), next(now.size());
    for (int y = 0; y < picture.height; ++y) {
        std::fill(next.begin(), next.end(), 0.f);
        const bool back = y % 2;
        for (std::size_t i = 0; i < width; ++i) {
            const auto x = back ? width - 1 - i : i;
            const auto* from = picture.at(static_cast<int>(x), y);
            float wanted[3];
            for (std::size_t c = 0; c < 3; ++c) wanted[c] = std::clamp(static_cast<float>(from[c] * light) + now[(x + 1) * 3 + c], 0.f, 255.f);
            std::size_t best = 0;
            float least = std::numeric_limits<float>::max();
            for (std::size_t n = 0; n < 256; ++n) {
                if (!usable[n]) continue;
                const float r = wanted[0] - palette[n][0], g = wanted[1] - palette[n][1], b = wanted[2] - palette[n][2];
                const float off = 3 * r * r + 5 * g * g + 2 * b * b;
                if (off < least) least = off, best = n;
            }
            out[static_cast<std::size_t>(y) * width + x] = static_cast<std::uint8_t>(best);
            const auto ahead = back ? x : x + 2, behind = back ? x + 2 : x;
            for (std::size_t c = 0; c < 3; ++c) {
                const float off = (wanted[c] - static_cast<float>(palette[best][c])) * 0.85f; // a little less keeps small pictures calm
                now[ahead * 3 + c] += off * 7 / 16;
                next[behind * 3 + c] += off * 3 / 16;
                next[(x + 1) * 3 + c] += off * 5 / 16;
                next[ahead * 3 + c] += off / 16;
            }
        }
        std::swap(now, next);
    }
    return out;
}
}
