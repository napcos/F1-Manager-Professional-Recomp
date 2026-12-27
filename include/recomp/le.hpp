#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace recomp {
using Bytes = std::vector<std::uint8_t>;
struct Object {
    std::uint32_t size, base, flags, first_page, pages;
};
struct Header {
    std::size_t offset;
    std::uint32_t pages, page_size, last_page_size, entry_object, entry_offset,
        stack_object, stack_offset, object_table, page_table, data_pages,
        fixup_size, fixup_table, fixup_records;
    std::vector<Object> objects;
};
struct FixupPage {
    std::size_t page, offset, size;
};
struct Image {
    Object object;
    Bytes bytes;
};
Bytes read_file(const std::filesystem::path& path);
std::string sha256(const Bytes& data);
Header inspect(const Bytes& data);
std::vector<Image> load(const Bytes& data);
std::vector<FixupPage> fixup_pages(const Bytes& data);
}
