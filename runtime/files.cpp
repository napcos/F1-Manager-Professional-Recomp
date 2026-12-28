#include "files.hpp"
#include "state.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;
enum { ok = 0, not_found = 2, no_path = 3, too_many = 4, access_denied = 5, bad_handle = 6, bad_request = 1 };

Files::Files(const fs::path& program, fs::path user)
    : image_(program, std::ios::binary), attached_(recomp::Attachment::find(image_, recomp::Attachment::disc)),
      disc_(image_, attached_.offset, attached_.length), user_(std::move(user)) {
    fs::create_directories(user_);
}

void Files::provide(const std::string& name, std::string contents) { provided_[recomp::Disc::normalize(name)] = std::move(contents); }

// Drops the drive letter, as every drive has the same files, and resolves "." and "..", which cannot leave the root.
std::string Files::relative(const std::string& path) const {
    std::string rest = recomp::Disc::normalize(path);
    if (rest.size() >= 2 && rest[1] == ':') rest.erase(0, 2);
    if (rest.empty() || rest[0] != '/') rest = directory_ + "/" + rest;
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
    return !name.empty() && (fs::is_regular_file(user_ / name) || disc_.find(name) || provided_.count(name));
}

std::uint32_t Files::size(const std::string& path) const {
    const auto name = relative(path);
    std::error_code error;
    if (fs::is_regular_file(user_ / name, error)) return static_cast<std::uint32_t>(fs::file_size(user_ / name));
    if (const auto* source = disc_.find(name)) return source->size;
    const auto provided = provided_.find(name);
    return provided == provided_.end() ? 0 : static_cast<std::uint32_t>(provided->second.size());
}

// Finds a file where it is now, without copying it.
std::unique_ptr<Files::Open> Files::open_existing(const std::string& name, bool write, int& error) const {
    const auto local = user_ / name;
    auto file = std::make_unique<Open>();
    file->name = name;
    file->write = write;
    error = ok;
    if (fs::is_regular_file(local)) {
        file->user.open(local, std::ios::binary | std::ios::in | (write ? std::ios::out : std::ios::openmode{}));
        if (!file->user) error = access_denied;
        else file->size = static_cast<std::uint32_t>(fs::file_size(local));
    } else if (const auto* source = disc_.find(name)) {
        file->disc = source;
        file->size = source->size;
    } else if (const auto provided = provided_.find(name); provided != provided_.end()) {
        file->provided = &provided->second;
        file->size = static_cast<std::uint32_t>(provided->second.size());
    } else {
        error = not_found;
    }
    return file;
}

int Files::open(const std::string& path, bool write, int& handle) {
    const auto name = relative(path);
    if (name.empty()) return not_found;
    const auto local = user_ / name;
    const auto* source = disc_.find(name);
    if (write && !fs::exists(local) && source) {
        // First write to a disc file: work on a copy.
        std::string bytes(source->size, '\0');
        disc_.read(*source, 0, bytes.data(), source->size);
        fs::create_directories(local.parent_path());
        std::ofstream(local, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    int error = ok;
    auto file = open_existing(name, write, error);
    return error ? error : add(std::move(file), handle);
}

int Files::create(const std::string& path, int& handle) {
    const auto name = relative(path);
    if (name.empty()) return access_denied;
    const auto local = user_ / name;
    fs::create_directories(local.parent_path());
    auto file = std::make_unique<Open>();
    file->name = name;
    file->write = true;
    file->user.open(local, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
    if (!file->user) return access_denied;
    return add(std::move(file), handle);
}

namespace {
// Files the game keeps while it runs. Those of its own saved games end in the
// number of the save.
bool is_working_file(const fs::path& path) {
    const auto extension = path.extension().string();
    return !(extension.size() == 4 && std::all_of(extension.begin() + 1, extension.end(), [](char c) { return c >= '0' && c <= '9'; })) &&
           extension != ".INF" && extension != ".CFG" && extension != ".INI";
}
}

void Files::state(State& state) {
    const auto folder = user_ / "SAVE";
    std::map<std::string, std::string> working;
    for (auto& [handle, file] : open_)
        if (file->user.is_open()) file->user.flush();
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(folder, error)) {
        const bool open = std::any_of(open_.begin(), open_.end(), [&](const auto& f) { return f.second->name == "SAVE/" + entry.path().filename().string(); });
        if (!entry.is_regular_file() || !(open || is_working_file(entry.path()))) continue;
        std::ifstream in(entry.path(), std::ios::binary);
        working[entry.path().filename().string()] = {std::istreambuf_iterator<char>(in), {}};
    }
    struct Saved {
        std::int32_t handle;
        std::string name;
        bool write;
        std::uint32_t position;
    };
    std::vector<Saved> saved;
    if (!state.loading()) {
        for (const auto& [handle, file] : open_) saved.push_back({handle, file->name, file->write, file->position});
        state.text(directory_);
        auto left = state.count(working.size());
        for (auto it = working.begin(); left; --left, ++it) {
            auto name = it->first;
            state.text(name);
            state.text(it->second);
        }
        saved.resize(state.count(saved.size()));
        for (auto& file : saved) {
            state.values(file.handle, file.write, file.position);
            state.text(file.name);
        }
        return;
    }

    std::string directory;
    state.text(directory);
    std::map<std::string, std::string> wanted;
    for (auto left = state.count(0); left; --left) {
        std::string name;
        state.text(name);
        state.text(wanted[name]);
    }
    saved.resize(state.count(0));
    for (auto& file : saved) {
        state.values(file.handle, file.write, file.position);
        state.text(file.name);
        const bool own = file.name.compare(0, 5, "SAVE/") == 0;
        // The game removes and makes some of these while it starts.
        if (own && !exists("/" + file.name) && !wanted.count(file.name.substr(5))) wanted[file.name.substr(5)];
        if (!exists("/" + file.name) && !(own && wanted.count(file.name.substr(5))))
            throw std::runtime_error("There is no " + file.name + " any more");
    }

    open_.clear();
    directory_ = directory;
    fs::create_directories(folder);
    for (const auto& [name, contents] : working)
        if (!wanted.count(name)) fs::remove(folder / name, error);
    for (const auto& [name, contents] : wanted) {
        const auto old = working.find(name);
        if (old != working.end() && old->second == contents) continue;
        std::ofstream(folder / name, std::ios::binary).write(contents.data(), static_cast<std::streamsize>(contents.size()));
    }
    for (const auto& file : saved) {
        int failed = ok;
        open_[file.handle] = open_existing(file.name, file.write, failed);
        open_[file.handle]->position = file.position;
    }
}

int Files::close(int handle) { return open_.erase(handle) ? ok : bad_handle; }

int Files::read(int handle, void* out, std::uint32_t size, std::uint32_t& done) {
    auto* file = get(handle);
    if (!file) return bad_handle;
    done = file->position >= file->size ? 0 : std::min(size, file->size - file->position);
    if (file->disc) {
        done = disc_.read(*file->disc, file->position, out, done);
    } else if (file->provided) {
        std::copy_n(file->provided->data() + std::min(file->position, file->size), done, static_cast<char*>(out));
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
    if (file->disc || file->provided) return access_denied;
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

int Files::change_directory(const std::string& path) {
    const auto name = relative(path);
    const auto first = disc_.files().lower_bound(name + "/");
    const bool on_disc = first != disc_.files().end() && first->first.compare(0, name.size() + 1, name + "/") == 0;
    if (!name.empty() && !on_disc && !fs::is_directory(user_ / name)) return no_path;
    directory_ = name;
    return ok;
}

std::vector<std::string> Files::match(const std::string& pattern) const {
    const auto full = relative(pattern);
    const auto slash = full.rfind('/');
    const auto folder = slash == std::string::npos ? "" : full.substr(0, slash + 1);
    auto wanted = full.substr(folder.size());
    if (wanted == "*.*") wanted = "*";
    const std::function<bool(const char*, const char*)> matches = [&](const char* p, const char* n) {
        if (*p == '*') return matches(p + 1, n) || (*n && matches(p, n + 1));
        return *p ? *n && (*p == '?' || *p == *n) && matches(p + 1, n + 1) : !*n;
    };
    std::set<std::string> names;
    for (const auto& file : disc_.files())
        if (file.first.compare(0, folder.size(), folder) == 0 && file.first.find('/', folder.size()) == std::string::npos)
            names.insert(file.first.substr(folder.size()));
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(user_ / folder, error))
        if (entry.is_regular_file()) names.insert(entry.path().filename().string());
    std::vector<std::string> found;
    for (const auto& name : names)
        if (matches(wanted.c_str(), name.c_str())) found.push_back(name);
    return found;
}
