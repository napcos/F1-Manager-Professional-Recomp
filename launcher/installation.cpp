#include "installation.hpp"

#include "payload.hpp"
#include "recomp/language.hpp"
#include "tools.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <stdexcept>

extern "C" const EmbeddedFile launcher_files[]; // the runtime and the licenses

namespace fs = std::filesystem;

const EmbeddedFile& embedded(const char* name) {
    const auto* file = launcher_files;
    while (file->name && std::strcmp(file->name, name) != 0) ++file;
    if (!file->name) throw std::runtime_error("The launcher was built without " + std::string(name));
    return *file;
}

void installation::run(const fs::path& disc, const fs::path& backgrounds, const fs::path& films, const fs::path& folder, const std::function<void(install::Progress)>& report,
                       const std::atomic<bool>& cancel) {
    const auto &runtime = embedded("runtime"), &licenses = embedded("licenses");
    install::run({disc, backgrounds, films, folder, runtime.data, runtime.size}, report, cancel);
    std::ofstream(folder / "LICENZE.txt", std::ios::binary).write(reinterpret_cast<const char*>(licenses.data), static_cast<std::streamsize>(licenses.size));
    std::error_code error;
    if (!fs::exists(recomp::language_file(folder / "f1-data"), error)) recomp::write_language(folder / "f1-data");
    // The game would do this at its first start. Nothing is lost without it.
    report({install::Step::shaders, -1});
    tools::run_program(folder / install::program_name, {"--prepare-shaders"}, folder / "f1.log", std::chrono::seconds(60), cancel);
}

fs::path installation::data_folder() {
#ifdef _WIN32
    const auto* folder = _wgetenv(L"RECOMPLAUNCHER_DATA");
#else
    const auto* folder = std::getenv("RECOMPLAUNCHER_DATA");
#endif
    return folder ? fs::path(folder) : fs::path();
}

fs::path installation::game_folder() {
    const auto data = data_folder();
    return data.empty() ? data : data / "game";
}
