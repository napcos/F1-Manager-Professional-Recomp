#pragma once
#include "recomp/attached_disc.hpp"
#include "recomp/disc.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

class State;

// DOS file handles. The game reads from the disc
// image attached to the program; anything it writes goes to a
// separate folder, whose files then take priority over the disc.
class Files {
public:
    // The program that carries the disc image, and the folder to write to.
    Files(const std::filesystem::path& program, std::filesystem::path user);

    // Adds a read-only file that is neither on the disc nor in the user's folder.
    void provide(const std::string& name, std::string contents);

    // Results are DOS error codes, 0 for success.
    int open(const std::string& path, bool write, int& handle);
    int create(const std::string& path, int& handle);
    int close(int handle);
    int read(int handle, void* out, std::uint32_t size, std::uint32_t& done);
    int write(int handle, const void* data, std::uint32_t size, std::uint32_t& done);
    int seek(int handle, std::int32_t offset, int origin, std::uint32_t& position);
    int remove(const std::string& path);
    bool exists(const std::string& path) const;
    std::uint32_t size(const std::string& path) const;
    int change_directory(const std::string& path);
    const std::string& directory() const { return directory_; } // relative to the root, with '/'
    // Names in a directory that match a DOS pattern.
    std::vector<std::string> match(const std::string& pattern) const;
    // Open files, and the contents of the game's working files. Saved games of
    // the game itself are left alone. Throws before changing anything when a
    // file that was open no longer exists.
    void state(State& state);
    std::uint32_t disc_sectors() const { return disc_.sectors(); }

private:
    struct Open {
        std::string name;
        bool write = false;
        const recomp::Disc::File* disc = nullptr;
        const std::string* provided = nullptr;
        std::fstream user;
        std::uint32_t position = 0;
        std::uint32_t size = 0;
    };
    std::ifstream image_;
    recomp::AttachedDisc attached_;
    recomp::Disc disc_;
    std::filesystem::path user_;
    std::map<int, std::unique_ptr<Open>> open_;

    std::string directory_;
    std::map<std::string, std::string> provided_;

    std::string relative(const std::string& path) const;
    std::unique_ptr<Open> open_existing(const std::string& name, bool write, int& error) const;
    int add(std::unique_ptr<Open> file, int& handle);
    Open* get(int handle);
};
