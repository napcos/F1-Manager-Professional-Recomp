#include "payload.hpp"

extern "C" const EmbeddedFile installer_files[];

namespace {
TextFiles folder(const std::string& path) {
    TextFiles found;
    for (const auto* file = installer_files; file->name; ++file) {
        const std::string name = file->name;
        if (name.compare(0, path.size(), path) == 0)
            found[name.substr(path.size())] = std::string(reinterpret_cast<const char*>(file->data), static_cast<std::size_t>(file->size));
    }
    return found;
}
}

TextFiles payload::hints(const std::string& program) { return folder("hints/" + program + "/"); }
TextFiles payload::includes() { return folder("include/"); }
