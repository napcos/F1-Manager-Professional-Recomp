#pragma once
#include "recomp/host.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <optional>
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
struct FixupRecord {
    std::size_t page, file_offset, encoded_size;
    std::uint8_t source_type, target_flags;
    std::uint16_t target_object;
    std::optional<std::uint32_t> target_offset;
    std::vector<std::int32_t> source_offsets;
};
struct Image {
    Object object;
    Bytes bytes;
};
Bytes read_file(const std::filesystem::path& path);
std::string sha256(const Bytes& data);
// The same, for data that comes in parts.
class Sha256 {
public:
    void add(const void* data, std::size_t size);
    std::string finish(); // once, at the end
private:
    std::uint32_t state_[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
      0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::uint8_t block_[64]{};
    std::uint64_t size_=0;
    void block(const std::uint8_t* data);
};
Header inspect(const Bytes& data);
std::vector<Image> load(const Bytes& data);
std::vector<Image> load_relocated(const Bytes& data,
    const std::vector<std::uint16_t>& selectors = {});
std::vector<FixupPage> fixup_pages(const Bytes& data);
std::vector<FixupRecord> decode_internal_fixups(const Bytes& data);
}
