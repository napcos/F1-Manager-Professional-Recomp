#pragma once
#include "recomp/language.hpp"
#include "tools.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <vector>

// A file that only gets its name once it is complete.
class NewFile {
public:
    explicit NewFile(const std::filesystem::path& path) : path_(path), unfinished_(path) {
        unfinished_ += ".new";
        out.open(unfinished_, std::ios::binary);
        if (!out) full();
    }
    ~NewFile() {
        if (finished_) return;
        out.close();
        std::error_code ignored;
        std::filesystem::remove(unfinished_, ignored);
    }
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;
    void write(const void* data, std::uint64_t size) {
        if (!out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) full();
    }
    void copy(std::istream& in, std::uint64_t size, const std::function<void(std::uint64_t)>& copied, const std::atomic<bool>& cancel) {
        std::vector<char> buffer(1 << 20);
        for (std::uint64_t done = 0; done < size;) {
            if (cancel) throw tools::Cancelled();
            const auto part = std::min<std::uint64_t>(buffer.size(), size - done);
            if (!in.read(buffer.data(), static_cast<std::streamsize>(part))) throw std::runtime_error(recomp::tr("Non riesco a leggere tutto il file del disco", "Cannot read the whole disc file"));
            write(buffer.data(), part);
            copied(done += part);
        }
    }
    void finish(bool program = false) {
        out.close();
        if (!out) full();
        if (program) std::filesystem::permissions(unfinished_, std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec | std::filesystem::perms::others_read | std::filesystem::perms::others_exec);
        std::error_code error;
        std::filesystem::rename(unfinished_, path_, error);
        if (error) throw std::runtime_error(recomp::tr("Non riesco a sostituire ", "Cannot replace ") + path_.filename().u8string() + recomp::tr(". Il gioco è ancora aperto?", ". Is the game still open?"));
        finished_ = true;
    }
    std::ofstream out;

private:
    [[noreturn]] static void full() { throw std::runtime_error(recomp::tr("Non riesco a scrivere: il disco è pieno o la cartella non è scrivibile", "Cannot write: the disk is full or the folder is read-only")); }
    std::filesystem::path path_, unfinished_;
    bool finished_ = false;
};
