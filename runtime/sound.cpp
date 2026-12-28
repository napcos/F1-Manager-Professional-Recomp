#include "sound.hpp"
#include "guest.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "state.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#else
#include <SDL.h>
#endif

namespace {
using Clock = std::chrono::steady_clock;

struct Format {
    unsigned rate;
    bool wide, stereo; // 16-bit signed or 8-bit unsigned samples

    unsigned bytes_per_second() const { return rate * (wide ? 2 : 1) * (stereo ? 2 : 1); }
    bool operator==(const Format& other) const { return rate == other.rate && wide == other.wide && stereo == other.stereo; }
};

// Sound kept queued ahead, so that a late refill is not heard.
constexpr unsigned queued_ms = 150;

class Output {
public:
    virtual ~Output() = default;
    // Whether to send more now. This sets the pace of the whole driver.
    virtual bool wants_more() = 0;
    // False when the sound could not be played.
    virtual bool play(const std::vector<std::uint8_t>& samples) = 0;
};

// Discards the sound at the pace a sound card would play it.
class Silent : public Output {
public:
    explicit Silent(Format format) : format_(format), end_(Clock::now()) {}
    bool wants_more() override { return end_ < Clock::now() + std::chrono::milliseconds(queued_ms); }
    bool play(const std::vector<std::uint8_t>& samples) override {
        end_ = std::max(end_, Clock::now()) + std::chrono::microseconds(samples.size() * 1000000ull / format_.bytes_per_second());
        return true;
    }

private:
    Format format_;
    Clock::time_point end_;
};

class Recording : public Silent {
public:
    Recording(Format format, const std::string& path) : Silent(format), file_(path, std::ios::binary) {
        const auto u16 = [&](unsigned v) { file_.put(static_cast<char>(v)).put(static_cast<char>(v >> 8)); };
        const auto u32 = [&](unsigned v) { u16(v), u16(v >> 16); };
        const unsigned frame = (format.wide ? 2 : 1) * (format.stereo ? 2 : 1);
        // The final size is unknown; players take the largest one as "to the end".
        file_ << "RIFF", u32(0xffffffff), file_ << "WAVEfmt ", u32(16), u16(1), u16(format.stereo ? 2 : 1);
        u32(format.rate), u32(format.bytes_per_second()), u16(frame), u16(format.wide ? 16 : 8);
        file_ << "data", u32(0xffffffff - 36);
    }
    bool play(const std::vector<std::uint8_t>& samples) override {
        file_.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size())).flush();
        return Silent::play(samples);
    }

private:
    std::ofstream file_;
};

#ifdef _WIN32
class Speakers : public Output {
public:
    explicit Speakers(Format format) : limit_(format.bytes_per_second() * queued_ms / 1000) {
        WAVEFORMATEX wave{};
        wave.wFormatTag = WAVE_FORMAT_PCM;
        wave.nChannels = format.stereo ? 2 : 1;
        wave.nSamplesPerSec = format.rate;
        wave.wBitsPerSample = format.wide ? 16 : 8;
        wave.nBlockAlign = static_cast<WORD>(wave.nChannels * wave.wBitsPerSample / 8);
        wave.nAvgBytesPerSec = format.bytes_per_second();
        if (waveOutOpen(&device_, WAVE_MAPPER, &wave, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) device_ = nullptr;
    }
    ~Speakers() override {
        if (!device_) return;
        waveOutReset(device_);
        for (auto& block : blocks_) waveOutUnprepareHeader(device_, &block->header, sizeof block->header);
        waveOutClose(device_);
    }
    bool ready() const { return device_; }
    bool wants_more() override {
        while (!blocks_.empty() && blocks_.front()->header.dwFlags & WHDR_DONE) {
            queued_ -= blocks_.front()->samples.size();
            waveOutUnprepareHeader(device_, &blocks_.front()->header, sizeof(WAVEHDR));
            blocks_.erase(blocks_.begin());
        }
        return blocks_.size() < 2 || queued_ + gathered_.size() < limit_;
    }
    bool play(const std::vector<std::uint8_t>& samples) override {
        // Halves can last 12 ms, too short for some systems to play without gaps.
        gathered_.insert(gathered_.end(), samples.begin(), samples.end());
        if (gathered_.size() < limit_ / 4) return true;
        blocks_.push_back(std::make_unique<Block>());
        auto& block = *blocks_.back();
        block.samples.swap(gathered_);
        block.header.lpData = reinterpret_cast<LPSTR>(block.samples.data());
        block.header.dwBufferLength = static_cast<DWORD>(block.samples.size());
        queued_ += block.samples.size();
        return waveOutPrepareHeader(device_, &block.header, sizeof block.header) == MMSYSERR_NOERROR &&
               waveOutWrite(device_, &block.header, sizeof block.header) == MMSYSERR_NOERROR;
    }

private:
    struct Block {
        std::vector<std::uint8_t> samples;
        WAVEHDR header{};
    };
    HWAVEOUT device_ = nullptr;
    std::vector<std::unique_ptr<Block>> blocks_;
    std::vector<std::uint8_t> gathered_; // not yet a block
    std::size_t limit_, queued_ = 0;
};
#else
class Speakers : public Output {
public:
    explicit Speakers(Format format) : limit_(format.bytes_per_second() * queued_ms / 1000) {
        SDL_AudioSpec wanted{};
        wanted.freq = static_cast<int>(format.rate);
        wanted.format = format.wide ? AUDIO_S16LSB : AUDIO_U8;
        wanted.channels = format.stereo ? 2 : 1;
        wanted.samples = 1024;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) device_ = SDL_OpenAudioDevice(nullptr, 0, &wanted, nullptr, 0);
        if (device_) SDL_PauseAudioDevice(device_, 0);
        else std::fprintf(stderr, "No sound: %s\n", SDL_GetError());
    }
    ~Speakers() override {
        if (device_) SDL_CloseAudioDevice(device_);
    }
    bool ready() const { return device_; }
    bool wants_more() override { return SDL_GetQueuedAudioSize(device_) < limit_; }
    bool play(const std::vector<std::uint8_t>& samples) override {
        return SDL_QueueAudio(device_, samples.data(), static_cast<Uint32>(samples.size())) == 0;
    }

private:
    SDL_AudioDeviceID device_ = 0;
    std::size_t limit_;
};
#endif

#pragma pack(push, 1)
struct Mode {
    std::uint16_t lowest_rate, usual_rate, highest_rate, smallest_half, largest_half;
    std::uint32_t flags; // 1: signed samples
};
// What the library reads from the driver, in low memory.
struct Shared {
    std::uint8_t supported[16];
    Mode modes[16];
    // Far pointers; the library fills in the first two and refills the half that is not active.
    std::uint16_t half_a[2], half_b[2];
    std::int16_t active;
};
#pragma pack(pop)

std::string recording_path;
Shared* shared = nullptr;
std::uint32_t shared_address = 0;
unsigned version_bytes_read = 0;
int volume = 127;
Format output_format{};
std::unique_ptr<Output> output;

bool playing = false;
bool sent = false; // the active half is on its way to the output
Clock::time_point last_switch;

std::unique_ptr<Output> open_output(Format format) {
    if (!recording_path.empty()) return std::make_unique<Recording>(format, recording_path);
    auto speakers = std::make_unique<Speakers>(format);
    if (speakers->ready()) return speakers;
    return std::make_unique<Silent>(format);
}

void set_volume(std::vector<std::uint8_t>& samples, bool wide) {
    const int level = volume;
    if (level == 127) return;
    if (wide) {
        for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
            std::int16_t value;
            std::memcpy(&value, &samples[i], 2);
            value = static_cast<std::int16_t>(value * level / 127);
            std::memcpy(&samples[i], &value, 2);
        }
    } else {
        for (auto& sample : samples) sample = static_cast<std::uint8_t>(128 + (sample - 128) * level / 127);
    }
}

std::uint32_t half_address(int half) {
    const auto* pointer = half ? shared->half_b : shared->half_a;
    return pointer[1] * 16u + pointer[0];
}

// The library writes the half that is not active, up to its end. A mark left
// there tells when it is done.
constexpr std::uint8_t mark[] = {0x4d, 0xa3, 0x17, 0xe9, 0x5c, 0xb1, 0x2e, 0xf6};

std::uint8_t* mark_place(int half) {
    return guest_pointer(half_address(half) + half_address(1) - half_address(0) - sizeof mark);
}

void send(const std::vector<std::uint8_t>& samples) {
    if (!output->play(samples)) output = std::make_unique<Silent>(output_format);
}

void send_silence(unsigned ms) {
    send(std::vector<std::uint8_t>(output_format.bytes_per_second() / 1000 * ms / 4 * 4, output_format.wide ? 0 : 128));
}

// Runs between the calls to the library's timer handler and not in a thread
// of its own: when several calls follow a delay, each gets a half to refill.
void update() {
    while (playing && output->wants_more()) {
        if (sent) {
            const auto now = Clock::now();
            const bool refilled = std::memcmp(mark_place(!shared->active), mark, sizeof mark) != 0;
            // The library only acts on a switch, so one that it missed has to be followed by another.
            if (!refilled && now < last_switch + std::chrono::milliseconds(500)) return;
            shared->active = !shared->active;
            last_switch = now;
            if (!refilled) return;
        }
        const auto* half = guest_pointer(half_address(shared->active));
        std::vector<std::uint8_t> samples(half, half + half_address(1) - half_address(0));
        std::memcpy(mark_place(shared->active), mark, sizeof mark);
        sent = true;
        set_volume(samples, output_format.wide);
        send(samples);
    }
}

void play(Format format) {
    if (!output || !(format == output_format)) {
        output.reset();
        output = open_output(output_format = format);
    }
    send_silence(queued_ms / 2); // time for the first refills
    shared->active = 0;
    sent = false;
    last_switch = Clock::now();
    playing = true;
}

void stop() {
    if (playing) send_silence(queued_ms / 4); // pushes out what the output still gathers
    playing = false;
}

void initialize(std::uint16_t driver) {
    if (!shared) {
        shared_address = memory::allocate_low(sizeof(Shared));
        shared = guest_pointer<Shared>(shared_address);
    }
    std::memset(shared, 0, sizeof *shared);
    // Mono and stereo, each with 8 and 16 bits, as a Sound Blaster 16.
    for (int i = 0; i < 4; ++i) {
        shared->supported[i] = 1;
        shared->modes[i] = {11025, 22050, 44100, static_cast<std::uint16_t>(i ? 512 : 128), 16384, i & 1u};
    }
    auto* header = guest_pointer(driver * 16u);
    std::memset(header + 0x0c, 0, 8);    // no list of settings to try, no environment variable
    std::memset(header + 0x2e, 0xff, 2); // no timer calls needed
}
}

void sound::start(Files& files, const std::string& recording) {
    recording_path = recording;
    interrupts::before_each(update);
    files.provide("DRIVERS/DIG.INI",
                  "DEVICE      Creative Labs Sound Blaster 16 or AWE32\r\n"
                  "DRIVER      SB16.DIG\r\n"
                  "IO_ADDR     220h\r\n"
                  "IRQ         5\r\n"
                  "DMA_8_bit   1\r\n"
                  "DMA_16_bit  5\r\n");
}

bool sound::driver_call(std::uint16_t driver, Call& call) {
    switch (call.ax) {
    case 0x300: // load
        initialize(driver);
        break;
    case 0x301: // formats and buffers
        call.ax = 0;
        call.bx = offsetof(Shared, half_a);
        call.cx = call.dx = static_cast<std::uint16_t>(shared_address >> 4);
        return true;
    case 0x302: // timer
    case 0x303: // settings from the environment
    case 0x304: // is the card there?
    case 0x305: // take over the card
        break;
    case 0x306: // let go of the card
    case 0x402: // stop after this half
        stop();
        break;
    case 0x400: // volume, -1 to read it
        if (call.dx <= 127) volume = call.dx;
        call.ax = static_cast<std::uint16_t>(volume);
        return true;
    case 0x401: // play: rate, format
        if (!playing) play({call.cx, (call.dx & 1) != 0, (call.dx & 2) != 0});
        break;
    case 0x403: // recording
    case 0x404:
    case 0x405: // extra functions of a particular driver
        call.ax = 0xffff;
        return true;
    default:
        return false;
    }
    call.ax = 1;
    return true;
}

void sound::state(State& state) {
    auto format = output_format;
    state.values(shared_address, version_bytes_read, volume, format, playing, sent);
    if (!state.loading()) return;
    shared = shared_address ? guest_pointer<Shared>(shared_address) : nullptr;
    if (playing && (!output || !(format == output_format))) {
        output.reset();
        output = open_output(format);
    }
    if (playing) output_format = format;
    last_switch = Clock::now();
}

bool sound::read_port(std::uint32_t port, std::uint32_t& value) {
    switch (port) {
    case 0x22a: // answer to the only command below: version 4.05, a Sound Blaster 16
        value = version_bytes_read++ & 1 ? 5 : 4;
        return true;
    case 0x22c: // ready for a command
        value = 0;
        return true;
    case 0x22e: // answer available
        value = 0xff;
        return true;
    }
    return false;
}

bool sound::write_port(std::uint32_t port, std::uint32_t value) {
    // 0x224 and 0x225 choose and set a volume. Only that of the CD is used, and no CD music is played.
    if (port == 0x224 || port == 0x225) return true;
    if (port != 0x22c || value != 0xe1) return false;
    version_bytes_read = 0;
    return true;
}
