#include "files.hpp"

#include <algorithm>
#include <utility>

namespace fs = std::filesystem;
enum { ok = 0, not_found = 2, too_many = 4, access_denied = 5, bad_handle = 6, bad_request = 1 };

Files::Files(const fs::path& iso, fs::path user)
    : image_(iso, std::ios::binary), disc_(image_), user_(std::move(user)) {
    fs::create_directories(user_);
}

// Drops the drive letter and resolves "." and "..", which cannot leave the root.
std::string Files::relative(const std::string& path) {
    std::string rest = recomp::Disc::normalize(path);
    if (rest.size() >= 2 && rest[1] == ':') rest.erase(0, 2);
    std::string out;
    for (std::size_t at = 0; at < rest.size();) {
        auto end = rest.find('/', at);
        if (end == std::string::npos) end = rest.size();
        const std::string part = rest.substr(at, end - at);
        at = end + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            const auto slash = out.rfind('/');
            out.erase(slash == std::string::npos ? 0 : slash);
        } else if (part.find(':') == std::string::npos) {
            out += (out.empty() ? "" : "/") + part;
        }
    }
    return out;
}

// Handles 0 to 4 are the standard DOS ones. The game's C library has room for
// 20 and counts on DOS to refuse more.
int Files::add(std::unique_ptr<Open> file, int& handle) {
    for (handle = 5; handle < 20; ++handle) {
        if (open_.count(handle)) continue;
        open_[handle] = std::move(file);
        return ok;
    }
    return too_many;
}

Files::Open* Files::get(int handle) {
    const auto it = open_.find(handle);
    return it == open_.end() ? nullptr : it->second.get();
}

bool Files::exists(const std::string& path) const {
    const auto name = relative(path);
    return !name.empty() && (fs::is_regular_file(user_ / name) || disc_.find(name));
}

int Files::open(const std::string& path, bool write, int& handle) {
    const auto name = relative(path);
    if (name.empty()) return not_found;
    const auto local = user_ / name;
    const auto* source = disc_.find(name);
    auto file = std::make_unique<Open>();
    if (write && !fs::exists(local) && source) {
        // First write to a disc file: work on a copy.
        std::string bytes(source->size, '\0');
        disc_.read(*source, 0, bytes.data(), source->size);
        fs::create_directories(local.parent_path());
        std::ofstream(local, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    if (fs::is_regular_file(local)) {
        file->user.open(local, std::ios::binary | std::ios::in | (write ? std::ios::out : std::ios::openmode{}));
        if (!file->user) return access_denied;
        file->size = static_cast<std::uint32_t>(fs::file_size(local));
    } else if (source) {
        file->disc = source;
        file->size = source->size;
    } else {
        return not_found;
    }
    return add(std::move(file), handle);
}

int Files::create(const std::string& path, int& handle) {
    const auto name = relative(path);
    if (name.empty()) return access_denied;
    const auto local = user_ / name;
    fs::create_directories(local.parent_path());
    auto file = std::make_unique<Open>();
    file->user.open(local, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
    if (!file->user) return access_denied;
    return add(std::move(file), handle);
}

int Files::close(int handle) { return open_.erase(handle) ? ok : bad_handle; }

int Files::read(int handle, void* out, std::uint32_t size, std::uint32_t& done) {
    auto* file = get(handle);
    if (!file) return bad_handle;
    done = file->position >= file->size ? 0 : std::min(size, file->size - file->position);
    if (file->disc) {
        done = disc_.read(*file->disc, file->position, out, done);
    } else if (done) {
        file->user.clear();
        file->user.seekg(file->position);
        file->user.read(static_cast<char*>(out), done);
        done = static_cast<std::uint32_t>(file->user.gcount());
    }
    file->position += done;
    return ok;
}

int Files::write(int handle, const void* data, std::uint32_t size, std::uint32_t& done) {
    auto* file = get(handle);
    if (!file) return bad_handle;
    if (file->disc) return access_denied;
    file->user.clear();
    file->user.seekp(file->position);
    if (!file->user.write(static_cast<const char*>(data), size)) return access_denied;
    done = size;
    file->position += size;
    file->size = std::max(file->size, file->position);
    return ok;
}

int Files::seek(int handle, std::int32_t offset, int origin, std::uint32_t& position) {
    auto* file = get(handle);
    if (!file) return bad_handle;
    if (origin < 0 || origin > 2) return bad_request;
    const std::int64_t base = origin == 0 ? 0 : origin == 1 ? file->position : file->size;
    // DOS takes the offset as unsigned from the start of the file.
    const std::int64_t target = origin == 0 ? static_cast<std::uint32_t>(offset) : base + offset;
    position = file->position = static_cast<std::uint32_t>(target);
    return ok;
}

int Files::remove(const std::string& path) {
    const auto name = relative(path);
    std::error_code error;
    return !name.empty() && fs::remove(user_ / name, error) ? ok : not_found;
}
