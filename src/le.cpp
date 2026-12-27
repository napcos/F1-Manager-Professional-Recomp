#include "recomp/le.hpp"
#include <algorithm>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace recomp {
namespace {
constexpr std::size_t max_image = 128u * 1024u * 1024u;
constexpr std::size_t max_total = 256u * 1024u * 1024u;
void range(const Bytes& data, std::uint64_t start, std::uint64_t size) {
    if (start > data.size() || size > data.size() - start)
        throw std::runtime_error("Truncated or invalid LE range");
}
std::uint32_t u32(const Bytes& b, std::uint64_t p) {
    range(b, p, 4);
    return std::uint32_t(b[p]) | (std::uint32_t(b[p+1]) << 8) |
           (std::uint32_t(b[p+2]) << 16) | (std::uint32_t(b[p+3]) << 24);
}
}
Bytes read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open input");
    const auto size = in.tellg();
    if (size < 0 || size > std::streamoff(max_total))
        throw std::runtime_error("Invalid or oversized input");
    Bytes b(static_cast<std::size_t>(size));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(b.data()), size))
        throw std::runtime_error("Cannot read input");
    return b;
}
Header inspect(const Bytes& b) {
    range(b, 0, 64);
    if (b[0] != 'M' || b[1] != 'Z') throw std::runtime_error("Expected MZ");
    const std::uint64_t h = u32(b, 60);
    range(b, h, 176);
    if (b[h] != 'L' || b[h+1] != 'E' || b[h+2] || b[h+3])
        throw std::runtime_error("Expected little-endian LE");
    const auto get = [&](std::uint32_t p) { return u32(b, h+p); };
    Header out{static_cast<std::size_t>(h), get(0x14), get(0x28), get(0x2c),
        get(0x18), get(0x1c), get(0x20), get(0x24), get(0x40), get(0x48),
        get(0x80), get(0x30), get(0x68), get(0x6c), {}};
    const auto count = get(0x44);
    const auto table = h + out.object_table;
    if (out.object_table < 176 || count > 65536)
        throw std::runtime_error("Invalid object table");
    range(b, table, std::uint64_t(count)*24);
    for (std::uint32_t i=0; i<count; ++i) {
        const auto p = table + std::uint64_t(i)*24;
        out.objects.push_back({u32(b,p),u32(b,p+4),u32(b,p+8),u32(b,p+12),u32(b,p+16)});
    }
    return out;
}
std::vector<Image> load(const Bytes& b) {
    const auto h = inspect(b);
    const auto table = std::uint64_t(h.offset) + h.page_table;
    const auto last = h.last_page_size ? h.last_page_size : h.page_size;
    if (!h.page_size || last > h.page_size || h.page_table < 176)
        throw std::runtime_error("Invalid page table");
    range(b, table, std::uint64_t(h.pages)*4);
    std::vector<Image> out;
    std::size_t total = 0;
    for (const auto& o : h.objects) {
        if (o.size > max_image || o.size > max_total-total)
            throw std::runtime_error("Object image exceeds limit");
        if (o.pages && (!o.first_page || std::uint64_t(o.first_page)+o.pages-1 > h.pages))
            throw std::runtime_error("Invalid object page range");
        if (o.pages && std::uint64_t(o.pages-1)*h.page_size >= o.size)
            throw std::runtime_error("Page lies beyond object");
        total += o.size;
        Image img{o, Bytes(o.size, 0)};
        for (std::uint32_t i=0; i<o.pages; ++i) {
            const auto p = table + (std::uint64_t(o.first_page)+i-1)*4;
            const auto number = (std::uint32_t(b[p]) << 16) |
                (std::uint32_t(b[p+1]) << 8) | b[p+2];
            if (b[p+3] == 3) continue;
            if (b[p+3] != 0 || !number || number > h.pages)
                throw std::runtime_error("Unsupported page encoding");
            const auto start = std::uint64_t(h.data_pages) + std::uint64_t(number-1)*h.page_size;
            const auto size = number == h.pages ? last : h.page_size;
            range(b, start, size);
            const auto dest = std::uint64_t(i)*h.page_size;
            const auto n = std::min<std::uint64_t>(size, o.size-dest);
            std::copy_n(b.begin()+static_cast<std::ptrdiff_t>(start),
                static_cast<std::size_t>(n), img.bytes.begin()+static_cast<std::ptrdiff_t>(dest));
        }
        out.push_back(std::move(img));
    }
    return out;
}
std::vector<FixupPage> fixup_pages(const Bytes& b) {
    const auto h = inspect(b);
    const auto table = std::uint64_t(h.offset) + h.fixup_table;
    const auto records = std::uint64_t(h.offset) + h.fixup_records;
    const auto end = table + h.fixup_size;
    const auto table_end = table + (std::uint64_t(h.pages)+1)*4;
    if (h.fixup_table < 176 || table_end > records || records > end || end > b.size())
        throw std::runtime_error("Invalid or overlapping fixup tables");
    if (u32(b,table) != 0) throw std::runtime_error("Invalid initial fixup offset");
    std::vector<FixupPage> result;
    for (std::uint32_t i=0; i<h.pages; ++i) {
        const auto a = u32(b,table+std::uint64_t(i)*4);
        const auto z = u32(b,table+(std::uint64_t(i)+1)*4);
        if (z < a || z > end-records) throw std::runtime_error("Invalid fixup page bounds");
        result.push_back({std::size_t(i)+1, static_cast<std::size_t>(records+a), z-a});
    }
    return result;
}
}
