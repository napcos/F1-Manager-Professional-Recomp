#include "recomp/x86.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace recomp::x86 {
std::vector<Block> analyze(const std::vector<std::uint8_t>& bytes,
    std::uint32_t base,const Decoder& decoder,std::size_t limit) {
    if(!decoder) throw std::invalid_argument("No instruction decoder");
    if(bytes.empty()) return {};
    if(bytes.size()>(std::uint64_t{1}<<32)-base)
        throw std::runtime_error("Input wraps 32-bit address space");
    const auto end=std::uint64_t(base)+bytes.size();
    struct Node {Decoded decoded; std::vector<Edge> edges;};
    std::map<std::uint32_t,Node> nodes;
    std::set<std::uint32_t> leaders{base},pending{base};
    while(!pending.empty()) {
        const auto ip=*pending.begin();
        pending.erase(pending.begin());
        if(nodes.count(ip)) continue;
        if(nodes.size()>=limit) throw std::runtime_error("Instruction limit exceeded");
        const auto offset=ip-base;
        const auto available=std::min<std::size_t>(15,bytes.size()-offset);
        auto d=decoder(bytes.data()+offset,available);
        if(!d || !d->length || d->length>available || d->mnemonic.empty())
            throw std::runtime_error("Invalid instruction at offset "+std::to_string(offset));
        const auto next=std::uint64_t(ip)+d->length;
        auto after=nodes.lower_bound(ip);
        if(after!=nodes.end() && after->first<next)
            throw std::runtime_error("Overlapping instruction streams");
        if(after!=nodes.begin()) {
            auto prev=std::prev(after);
            if(std::uint64_t(prev->first)+prev->second.decoded.length>ip)
                throw std::runtime_error("Branch into instruction interior");
        }
        std::vector<Edge> edges;
        const auto flow=d->flow;
        if(flow==Flow::conditional || flow==Flow::jump || flow==Flow::call) {
            std::optional<std::uint32_t> dest;
            if(d->displacement) {
                dest=static_cast<std::uint32_t>(next)+static_cast<std::uint32_t>(*d->displacement);
                if(d->wrap16) *dest&=0xffffu;
            }
            edges.push_back({flow==Flow::call?EdgeKind::call:EdgeKind::branch,dest});
        }
        if(flow==Flow::next || flow==Flow::conditional || flow==Flow::call)
            edges.push_back({EdgeKind::fallthrough,static_cast<std::uint32_t>(next)});
        for(const auto& edge:edges) {
            if(!edge.target || *edge.target<base || *edge.target>=end) continue;
            if(flow!=Flow::next) leaders.insert(*edge.target);
            if(!nodes.count(*edge.target)) pending.insert(*edge.target);
        }
        nodes.emplace(ip,Node{std::move(*d),std::move(edges)});
    }
    // A backward edge may split a block discovered earlier.
    std::vector<Block> blocks;
    for(auto& [ip,node]:nodes) {
        if(leaders.count(ip)) blocks.push_back({ip,{},{}});
        auto& block=blocks.back();
        block.instructions.push_back({ip,std::move(node.decoded)});
        block.edges=std::move(node.edges);
    }
    return blocks;
}
}
