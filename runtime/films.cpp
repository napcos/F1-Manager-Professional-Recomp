#include "films.hpp"

#include "codec_api.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {
using Clock = std::chrono::steady_clock;
constexpr int game_width = 320, game_height = 200;
constexpr int first_colour = 1, colours = 248; // that a film sets
constexpr std::uint32_t starts_here = 1u << 31;

struct Packet { // a compressed frame
    std::uint64_t at;
    std::uint32_t size, frame;
    bool start; // whether decoding can begin with it
};
struct Film {
    std::string name;
    std::vector<Packet> packets; // in the order of decoding
};
struct Place {
    int film = -1, frame = -1;
    bool operator==(const Place& o) const { return film == o.film && frame == o.frame; }
};

std::uint64_t checksum(const std::uint8_t* numbers, const std::uint8_t* palette) {
    std::uint64_t sum = 0;
    const auto add = [&sum](const std::uint8_t* bytes, std::size_t size) {
        for (std::size_t i = 0; i < size; i += 8) {
            std::uint64_t word;
            std::memcpy(&word, bytes + i, 8);
            sum = (sum ^ word) * 0x9e3779b97f4a7c15u;
            sum ^= sum >> 32;
        }
    };
    add(numbers, game_width * game_height);
    add(palette + first_colour * 3, colours * 3);
    return sum;
}

template <class T>
T read(std::istream& in) {
    T value{};
    if (!in.read(reinterpret_cast<char*>(&value), sizeof value)) throw std::runtime_error("the file is cut short");
    return value;
}

class Decoder {
public:
    Decoder() { open(); }
    ~Decoder() { close(); }
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    void restart() {
        close();
        open();
    }
    // Hands over each finished frame, in the order of showing.
    template <class Take>
    void decode(const std::vector<std::uint8_t>& data, std::uint32_t frame, const Take& take) {
        std::uint8_t* planes[3] = {};
        SBufferInfo info{};
        info.uiInBsTimeStamp = frame;
        if (const auto state = decoder_->DecodeFrameNoDelay(data.data(), static_cast<int>(data.size()), planes, &info); state != dsErrorFree)
            throw std::runtime_error("a frame cannot be decoded (" + std::to_string(state) + ")");
        if (info.iBufferStatus == 1) take(planes, info);
    }
    template <class Take>
    void finish(const Take& take) {
        for (;;) {
            std::uint8_t* planes[3] = {};
            SBufferInfo info{};
            if (decoder_->FlushFrame(planes, &info) != dsErrorFree || info.iBufferStatus != 1) return;
            take(planes, info);
        }
    }

private:
    ISVCDecoder* decoder_ = nullptr;

    void open() {
        if (WelsCreateDecoder(&decoder_) != 0 || !decoder_) throw std::runtime_error("the decoder does not start");
        int quiet = WELS_LOG_QUIET;
        decoder_->SetOption(DECODER_OPTION_TRACE_LEVEL, &quiet);
        SDecodingParam wanted{};
        wanted.sVideoProperty.eVideoBsType = VIDEO_BITSTREAM_AVC;
        wanted.eEcActiveIdc = ERROR_CON_DISABLE;
        if (decoder_->Initialize(&wanted) != 0) {
            close();
            throw std::runtime_error("the decoder does not start");
        }
    }
    void close() {
        if (!decoder_) return;
        decoder_->Uninitialize();
        WelsDestroyDecoder(decoder_);
        decoder_ = nullptr;
    }
};

class Player {
public:
    explicit Player(const std::filesystem::path& file) : in_(file, std::ios::binary) {
        char magic[8];
        if (!in_.read(magic, sizeof magic) || std::memcmp(magic, "F1FILM01", sizeof magic) != 0) throw std::runtime_error("it is not a file of this version");
        const auto count = read<std::uint32_t>(in_);
        width_ = static_cast<int>(read<std::uint32_t>(in_));
        height_ = static_cast<int>(read<std::uint32_t>(in_));
        read<std::uint32_t>(in_);
        const auto size = read<std::uint64_t>(in_);
        if (count > 1000 || width_ < 16 || height_ < 16 || width_ > 7680 || height_ > 4320 || width_ % 2 || height_ % 2) throw std::runtime_error("it is damaged");
        if (size != std::filesystem::file_size(file)) throw std::runtime_error("it is not complete");
        std::vector<std::uint64_t> tables;
        for (std::uint32_t i = 0; i < count; ++i) {
            char name[17] = {};
            if (!in_.read(name, 16)) throw std::runtime_error("the file is cut short");
            films_.push_back({name, {}});
            const auto frames = read<std::uint32_t>(in_);
            read<std::uint32_t>(in_);
            if (!frames || frames > 1000000) throw std::runtime_error("it is damaged");
            films_.back().packets.resize(frames);
            tables.push_back(read<std::uint64_t>(in_));
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            auto& packets = films_[i].packets;
            in_.seekg(static_cast<std::streamoff>(tables[i]));
            for (std::size_t frame = 0; frame < packets.size(); ++frame) places_[read<std::uint64_t>(in_)].push_back({static_cast<int>(i), static_cast<int>(frame)});
            for (auto& packet : packets) {
                packet.at = read<std::uint64_t>(in_);
                packet.size = read<std::uint32_t>(in_);
                const auto frame = read<std::uint32_t>(in_);
                packet.frame = frame & ~starts_here;
                packet.start = frame & starts_here;
                if (packet.frame >= packets.size() || packet.at > size || packet.size > size - packet.at) throw std::runtime_error("it is damaged");
            }
            if (!packets[0].start) throw std::runtime_error("it is damaged");
        }
        thread_ = std::thread([this] { run(); });
    }
    ~Player() {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        changed_.notify_all();
        thread_.join();
    }

    void opened(const std::string& path) {
        auto name = path.substr(path.find_last_of("/\\:") + 1);
        for (auto& c : name) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
        for (std::size_t i = 0; i < films_.size(); ++i) {
            if (films_[i].name != name) continue;
            begun_ = static_cast<int>(i);
            shown_ = {};
            want({begun_, 0});
        }
    }

    films::Picture find(const std::uint8_t* numbers, const std::uint8_t* palette) {
        const auto now = Clock::now();
        const auto sum = checksum(numbers, palette);
        if (shown_.film < 0 || sum != last_sum_) {
            const auto found = places_.find(sum);
            if (found == places_.end()) {
                // The game sets the palette a moment before or after the picture.
                if (shown_.film < 0 || now - last_found_ > std::chrono::milliseconds(200)) return shown_ = {}, films::Picture{};
                return picture();
            }
            shown_ = choose(found->second);
            last_sum_ = sum;
            want(shown_);
        }
        last_found_ = now;
        std::unique_lock lock(mutex_);
        const auto ready = [this] {
            return broken_ || std::any_of(ready_.begin(), ready_.end(), [this](const auto& r) { return r.place == shown_; });
        };
        // Without anything to show instead it is worth waiting a little.
        if (current_.place.film != shown_.film) changed_.wait_for(lock, std::chrono::milliseconds(150), ready);
        for (auto& r : ready_)
            if (r.place == shown_ && !(current_.place == shown_)) {
                std::swap(current_, r);
                r.place = {}; // to be used again
                ++number_;
                changed_.notify_all();
            }
        lock.unlock();
        return picture();
    }

private:
    struct Ready {
        Place place;
        std::vector<std::uint8_t> pixels;
    };
    static constexpr int ahead = 6; // frames, about half a second

    std::ifstream in_; // after the constructor only for the thread
    int width_ = 0, height_ = 0;
    std::vector<Film> films_;
    std::unordered_map<std::uint64_t, std::vector<Place>> places_; // of the frames with this checksum

    int begun_ = -1; // the film that the game opened last
    Place shown_;    // what the game shows; no film when that is something else
    std::uint64_t last_sum_ = 0, number_ = 0;
    Clock::time_point last_found_;
    Ready current_;

    std::mutex mutex_; // for these
    std::condition_variable changed_;
    Place wanted_;
    std::deque<Ready> ready_;
    bool broken_ = false, stopping_ = false;
    std::thread thread_;

    films::Picture picture() const {
        // A frame that is late: the one before stays.
        if (shown_.film < 0 || current_.place.film != shown_.film || current_.pixels.empty()) return {};
        return {current_.pixels.data(), width_, height_, number_};
    }

    // A few films begin with the same picture.
    Place choose(const std::vector<Place>& places) const {
        const int film = shown_.film >= 0 ? shown_.film : begun_;
        for (const auto& place : places)
            if (place.film == film && place.frame >= shown_.frame) return place;
        for (const auto& place : places)
            if (place.film == begun_) return place;
        return places[0];
    }

    void want(const Place& place) {
        const std::lock_guard lock(mutex_);
        wanted_ = place;
        changed_.notify_all();
    }

    bool needed(const Place& place) const { return place.film == wanted_.film && place.frame >= wanted_.frame && place.frame < wanted_.frame + ahead; }

    void run() {
        try {
            Decoder decoder;
            int film = -1;
            std::size_t next = 0; // packet
            int done = -1;        // the last finished frame
            std::vector<std::uint8_t> data;
            for (;;) {
                Place wanted;
                {
                    std::unique_lock lock(mutex_);
                    changed_.wait(lock, [&] {
                        if (stopping_) return true;
                        if (wanted_.film < 0) return false;
                        const int last = static_cast<int>(films_[static_cast<std::size_t>(wanted_.film)].packets.size()) - 1;
                        return film != wanted_.film || done < std::min(wanted_.frame + ahead - 1, last) || !has(wanted_);
                    });
                    if (stopping_) return;
                    wanted = wanted_;
                }
                const auto& packets = films_[static_cast<std::size_t>(wanted.film)].packets;
                // The last place before the wanted frame where decoding can start.
                std::size_t start = 0;
                for (std::size_t i = 0; i < packets.size(); ++i)
                    if (packets[i].start && static_cast<int>(packets[i].frame) <= wanted.frame) start = i;
                if (film != wanted.film || (done >= wanted.frame && !has_now(wanted)) || start > next) {
                    decoder.restart();
                    film = wanted.film, next = start, done = static_cast<int>(packets[start].frame) - 1;
                }
                const auto take = [&](std::uint8_t* const* planes, const SBufferInfo& info) {
                    done = static_cast<int>(info.uiOutYuvTimeStamp);
                    keep({film, done}, planes, info.UsrData.sSystemBuffer);
                };
                if (next < packets.size()) {
                    const auto& packet = packets[next++];
                    data.resize(packet.size);
                    in_.clear();
                    in_.seekg(static_cast<std::streamoff>(packet.at));
                    if (!in_.read(reinterpret_cast<char*>(data.data()), packet.size)) throw std::runtime_error("the file cannot be read");
                    decoder.decode(data, packet.frame, take);
                }
                if (next == packets.size()) {
                    decoder.finish(take);
                    if (done < static_cast<int>(packets.size()) - 1) throw std::runtime_error("frames are missing");
                }
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "Cannot go on with the restored films: %s\n", e.what());
            const std::lock_guard lock(mutex_);
            broken_ = true;
            changed_.notify_all();
        }
    }

    bool has(const Place& place) const {
        return current_.place == place || std::any_of(ready_.begin(), ready_.end(), [&](const auto& r) { return r.place == place; });
    }
    bool has_now(const Place& place) {
        const std::lock_guard lock(mutex_);
        return has(place);
    }

    void keep(const Place& place, std::uint8_t* const* planes, const SSysMEMBuffer& from) {
        Ready made;
        {
            const std::lock_guard lock(mutex_);
            if (!needed(place)) return;
            for (auto& r : ready_)
                if (!needed(r.place)) made.pixels.swap(r.pixels);
            ready_.erase(std::remove_if(ready_.begin(), ready_.end(), [this](const auto& r) { return !needed(r.place); }), ready_.end());
        }
        if (from.iWidth != width_ || from.iHeight != height_) throw std::runtime_error("a frame has another size");
        made.place = place;
        convert(planes, from, made.pixels);
        const std::lock_guard lock(mutex_);
        ready_.push_back(std::move(made));
        changed_.notify_all();
    }

    // From the colours of video (BT.601, 16 to 235), as the films were made.
    void convert(std::uint8_t* const* planes, const SSysMEMBuffer& from, std::vector<std::uint8_t>& to) const {
        const auto row = static_cast<std::size_t>((width_ * 3 + 3) & ~3);
        to.resize(row * static_cast<std::size_t>(height_));
        const auto limit = [](int value) { return static_cast<std::uint8_t>(std::clamp(value >> 16, 0, 255)); };
        for (int y = 0; y < height_; ++y) {
            const auto* light = planes[0] + y * from.iStride[0];
            const auto* blue = planes[1] + y / 2 * from.iStride[1];
            const auto* red = planes[2] + y / 2 * from.iStride[1];
            auto* out = &to[static_cast<std::size_t>(height_ - 1 - y) * row];
            for (int x = 0; x < width_; ++x, out += 3) {
                const int l = (light[x] - 16) * 76309 + 32768, b = blue[x / 2] - 128, r = red[x / 2] - 128;
                out[0] = limit(l + 132201 * b);
                out[1] = limit(l - 25675 * b - 53279 * r);
                out[2] = limit(l + 104597 * r);
            }
        }
    }
};

std::unique_ptr<Player> player;
}

void films::start(const std::filesystem::path& file) {
    player.reset();
    std::error_code error;
    if (!std::filesystem::exists(file, error)) return;
    try {
        player = std::make_unique<Player>(file);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Cannot use %s: %s\n", file.string().c_str(), e.what());
    }
}

void films::opened(const std::string& name) {
    if (player) player->opened(name);
}

films::Picture films::find(const std::uint8_t* numbers, const std::uint8_t* palette) { return player ? player->find(numbers, palette) : Picture{}; }
