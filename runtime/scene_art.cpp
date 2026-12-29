#include "scene_art.hpp"

#include <algorithm>
#include <utility>

namespace {
// Empty pixels get the colour of their neighbours, which would otherwise
// darken the edges when pixels are blended.
void fill_empty(std::vector<std::uint8_t>& pixels, int width, int height) {
    std::vector<std::uint8_t> known(pixels.size() / 4);
    bool any = false, all = true;
    for (std::size_t i = 0; i < known.size(); ++i) known[i] = pixels[i * 4 + 3] != 0, any |= known[i] != 0, all &= known[i] != 0;
    if (!any || all) return;
    for (int round = 0; round < 4; ++round) {
        const auto before = known;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const auto at = static_cast<std::size_t>(y * width + x);
                if (before[at]) continue;
                int sum[3] = {}, count = 0;
                for (int v = std::max(y - 1, 0); v <= std::min(y + 1, height - 1); ++v)
                    for (int u = std::max(x - 1, 0); u <= std::min(x + 1, width - 1); ++u) {
                        const auto other = static_cast<std::size_t>(v * width + u);
                        if (!before[other]) continue;
                        ++count;
                        for (std::size_t c = 0; c < 3; ++c) sum[c] += pixels[other * 4 + c];
                    }
                if (!count) continue;
                for (std::size_t c = 0; c < 3; ++c) pixels[at * 4 + c] = static_cast<std::uint8_t>(sum[c] / count);
                known[at] = 1;
            }
    }
}

std::vector<std::uint8_t> half(const std::vector<std::uint8_t>& from, int width, int height) {
    const int to_width = std::max(width / 2, 1), to_height = std::max(height / 2, 1);
    std::vector<std::uint8_t> to(static_cast<std::size_t>(to_width) * static_cast<std::size_t>(to_height) * 4);
    auto* out = to.data();
    for (int y = 0; y < to_height; ++y)
        for (int x = 0; x < to_width; ++x, out += 4) {
            const int right = std::min(x * 2 + 1, width - 1), below = std::min(y * 2 + 1, height - 1);
            const std::uint8_t* four[4];
            std::size_t i = 0;
            int cover = 0;
            for (const int v : {y * 2, below})
                for (const int u : {x * 2, right}) four[i] = &from[(static_cast<std::size_t>(v) * static_cast<std::size_t>(width) + static_cast<std::size_t>(u)) * 4], cover += four[i++][3];
            for (std::size_t c = 0; c < 3; ++c) {
                int sum = 0;
                for (const auto* p : four) sum += cover ? p[c] * p[3] : p[c];
                out[c] = static_cast<std::uint8_t>(cover ? (sum + cover / 2) / cover : sum / 4);
            }
            out[3] = static_cast<std::uint8_t>((cover + 2) / 4);
        }
    return to;
}

SceneArt::Levels all_sizes(std::vector<std::uint8_t> pixels, int width, int height, std::size_t most) {
    SceneArt::Levels levels;
    fill_empty(pixels, width, height);
    while (pixels.size() > most) pixels = half(pixels, width, height), width = std::max(width / 2, 1), height = std::max(height / 2, 1);
    levels.width = width, levels.height = height;
    levels.sizes.push_back(std::move(pixels));
    while (width > 1 || height > 1) {
        levels.sizes.push_back(half(levels.sizes.back(), width, height));
        width = std::max(width / 2, 1), height = std::max(height / 2, 1);
    }
    return levels;
}
}

SceneArt::SceneArt(std::shared_ptr<const SpriteArt> art) : art_(std::move(art)) {
    if (art_) thread_ = std::thread([this] { run(); });
}

SceneArt::~SceneArt() {
    if (!thread_.joinable()) return;
    {
        const std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

SceneArt::Levels SceneArt::plain(const SceneTexture& texture, const Palette& palette) {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(texture.numbers.size() * 4);
    for (const auto number : texture.numbers) {
        for (const float c : palette[number]) pixels.push_back(static_cast<std::uint8_t>(c * 255 + 0.5f));
        pixels.push_back(number ? 255 : 0);
    }
    return all_sizes(std::move(pixels), texture.width, texture.height, SIZE_MAX);
}

const SpriteArt::Look* SceneArt::find(const SceneTexture& texture) const {
    const auto* looks = art_ ? art_->find(texture.brighter ? texture.brighter->checksum : texture.checksum) : nullptr;
    return looks && !looks->empty() ? &looks->front() : nullptr;
}

void SceneArt::order(const SceneTexture& texture, std::size_t most) {
    const auto* look = find(texture);
    if (!look) return;
    ++ordered_;
    {
        const std::lock_guard lock(mutex_);
        orders_.push_back({texture.checksum, look->art, most});
    }
    changed_.notify_all();
}

bool SceneArt::take(std::uint64_t& checksum, Levels& levels) {
    const std::lock_guard lock(mutex_);
    if (done_.empty()) return false;
    checksum = done_.front().first, levels = std::move(done_.front().second);
    done_.pop_front();
    --ordered_;
    changed_.notify_all();
    return true;
}

void SceneArt::run() {
    constexpr std::size_t most_done = 4; // they are large
    std::unique_lock lock(mutex_);
    for (;;) {
        changed_.wait(lock, [&] { return stopping_ || (!orders_.empty() && done_.size() < most_done); });
        if (stopping_) return;
        const auto order = orders_.front();
        orders_.pop_front();
        lock.unlock();
        Levels levels;
        try {
            auto pixels = art_->read(order.art);
            for (std::size_t i = 0; i < pixels.team.size() / 2; ++i) pixels.colours[i * 4 + 3] = pixels.team[i * 2 + 1];
            if (pixels.width) levels = all_sizes(std::move(pixels.colours), pixels.width, pixels.height, order.most);
        } catch (const std::exception&) { // no memory
            levels = {};
        }
        lock.lock();
        done_.emplace_back(order.checksum, std::move(levels));
    }
}
