#pragma once
#include "convert.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

// Files that are part of this program. cmake/EmbedFiles.cmake puts them there.
struct EmbeddedFile {
    const char* name; // null after the last one
    const std::uint8_t* data;
    std::uint64_t size;
};

namespace payload {
TextFiles hints(const std::string& program); // for SR: a folder in "hints"
TextFiles includes();                        // for NASM
}
