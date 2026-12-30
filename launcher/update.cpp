#include "update.hpp"

#include "download.hpp"
#include "installation.hpp"
#include "new_file.hpp"
#include "recomp/language.hpp"
#include "recomp/le.hpp"
#include "tools.hpp"

#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <system_error>

namespace fs = std::filesystem;
using recomp::tr;
namespace {
#ifdef _WIN32
constexpr bool windows = true;
constexpr char start[] = "MZ";
#else
constexpr bool windows = false;
constexpr char start[] = "\x7f" "ELF";
#endif

// The file that the player opens. An AppImage runs a program inside itself.
fs::path find_program() {
    const auto own = tools::own_program();
#ifndef _WIN32
    const char *image = std::getenv("APPIMAGE"), *mounted = std::getenv("APPDIR");
    // The variables may also come from another AppImage that started this.
    if (image && mounted && own.string().compare(0, std::strlen(mounted) + 1, std::string(mounted) + "/") == 0) return fs::canonical(image);
#endif
    return own;
}

fs::path earlier() {
    auto path = update::program();
    return path += ".old";
}
}

// Found before that file gets another name, which the system would tell then.
fs::path update::program() {
    static const auto path = find_program();
    return path;
}

bool update::is_possible() { return *F1_RELEASES_URL && installation::data_folder().empty(); }

std::optional<release::Release> update::find(const std::atomic<bool>& cancel) {
    const auto list = download::whole(F1_RELEASES_URL "?per_page=30", 16u << 20, [](std::uint64_t, std::uint64_t) {}, cancel);
    return release::newest({list.begin(), list.end()}, F1_NUMBER, windows);
}

fs::path update::install(const release::Release& release, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel) {
    auto data = download::whole(release.url, 512u << 20, report, cancel);
    const auto damaged = [] { return std::runtime_error(tr("Il file scaricato non è completo o non è il launcher. Riprova.", "The downloaded file is incomplete or not the launcher. Try again.")); };
    if (data.size() != release.size || (!release.sha256.empty() && recomp::sha256(data) != release.sha256)) throw damaged();
    try {
        if (windows) data = release::unzip(data, "f1-launcher.exe");
    } catch (const std::exception&) {
        throw damaged();
    }
    if (data.size() < sizeof start || std::memcmp(data.data(), start, sizeof start - 1) != 0) throw damaged();

    const auto path = program();
    const auto cannot = [&] { return std::runtime_error(tr("Non riesco a sostituire il launcher. Controlla di poter scrivere in questa cartella:\n", "Cannot replace the launcher. Check that you can write to this folder:\n") + path.parent_path().u8string()); };
    std::error_code error;
    try {
        NewFile file(path);
        file.write(data.data(), data.size());
        if (cancel) throw tools::Cancelled();
        // A running program can get another name, but not be replaced on Windows.
        fs::remove(earlier(), error);
        fs::rename(path, earlier(), error);
        if (error) throw cannot();
        file.finish(true);
    } catch (const tools::Cancelled&) {
        throw;
    } catch (const std::exception&) {
        if (!fs::exists(path, error)) undo();
        throw cannot();
    }
    return path;
}

void update::undo() {
    std::error_code ignored;
    if (!fs::exists(earlier(), ignored)) return;
    fs::remove(program(), ignored);
    fs::rename(earlier(), program(), ignored);
}

void update::clean() {
    try {
        fs::remove(earlier());
    } catch (const std::exception&) {
        // The next start tries again.
    }
}
