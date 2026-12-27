#include "recomp/le.hpp"
#include <stdexcept>
#include <utility>

namespace recomp {
namespace {
class Reader {
    const Bytes& data_;
    std::size_t pos_, end_;
public:
    Reader(const Bytes& data, const FixupPage& page)
        : data_(data), pos_(page.offset), end_(page.offset+page.size) {}
    std::size_t pos() const { return pos_; }
    bool done() const { return pos_ == end_; }
    std::uint8_t byte() {
        if (pos_ >= end_) throw std::runtime_error("Truncated fixup record");
        return data_[pos_++];
    }
    std::uint32_t number(unsigned width) {
        std::uint32_t n=0;
        for (unsigned i=0;i<width;++i) n |= std::uint32_t(byte()) << (8*i);
        return n;
    }
    std::int32_t offset() {
        const auto n=number(2);
        return n >= 0x8000 ? std::int32_t(n)-65536 : std::int32_t(n);
    }
};
unsigned source_width(unsigned type) {
    switch (type) {
        case 0: return 1;
        case 2: case 5: return 2;
        case 3: case 7: case 8: return 4;
        case 6: return 6;
        default: throw std::runtime_error("Unknown fixup source type");
    }
}
}
std::vector<FixupRecord> decode_internal_fixups(const Bytes& data) {
    const auto h=inspect(data);
    if (!h.page_size) throw std::runtime_error("Zero LE page size");
    std::vector<FixupRecord> out;
    std::size_t total_sources=0;
    for (const auto& page:fixup_pages(data)) {
        Reader r(data,page);
        while (!r.done()) {
            const auto start=r.pos();
            try {
                const auto source=r.byte(), flags=r.byte();
                const auto type=source & 0x0f;
                const auto width=source_width(type);
                const bool list=(source&0x20)!=0;
                if (source&0xc0) throw std::runtime_error("Unsupported source flags");
                if ((source&0x10) && type!=2 && type!=3 && type!=6)
                    throw std::runtime_error("Invalid alias source type");
                // Only plain internal object references are decoded. Reject all
                // other layouts explicitly rather than guessing record lengths.
                if (flags & ~0x50u) throw std::runtime_error("Unsupported target flags");
                FixupRecord f{page.page,start,0,source,flags,0,std::nullopt,{}};
                unsigned count=1;
                if (list) {
                    count=r.byte();
                    if (!count) throw std::runtime_error("Empty source list");
                } else {
                    f.source_offsets.push_back(r.offset());
                }
                f.target_object=static_cast<std::uint16_t>(r.number((flags&0x40)?2:1));
                if (!f.target_object || f.target_object>h.objects.size())
                    throw std::runtime_error("Invalid target object ordinal");
                if (type!=2) f.target_offset=r.number((flags&0x10)?4:2);
                // Keep offsets signed: a fixup spanning two pages may start on
                // the previous page. This validates overlap, not object mapping.
                if (list) for (unsigned i=0;i<count;++i) f.source_offsets.push_back(r.offset());
                for (auto offset:f.source_offsets) {
                    if (std::int64_t(offset)+width<=0 || std::int64_t(offset)>=h.page_size)
                        throw std::runtime_error("Source does not intersect logical page");
                }
                if (out.size()>=1000000 || total_sources+count>4000000)
                    throw std::runtime_error("Fixup inspection exceeds resource limit");
                total_sources+=count;
                f.encoded_size=r.pos()-start;
                out.push_back(std::move(f));
            } catch (const std::runtime_error& e) {
                throw std::runtime_error("Fixup page "+std::to_string(page.page)+
                    ", file offset "+std::to_string(start)+": "+e.what());
            }
        }
    }
    return out;
}
}
