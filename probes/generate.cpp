#include "initializers.hpp"
#include <fstream>
#include <iostream>
#include <sstream>

// Linked from the emitter without its CLI.
std::string emit_fragment(const recomp::Bytes&,const std::string&);

namespace {
struct Range { unsigned start,end; };
// Half-open offsets in the first relocated LE object. Some ranges overlap
// because a continuation can enter an existing loop at a different point.
constexpr Range ranges[]={
    {0x119c82,0x119c8c},{0x12d5d2,0x12d61d},{0x12d611,0x12d617},
    {0x12d5d9,0x12d61d},{0x13c122,0x13c123},
    {0x12d6b1,0x12d6e0},{0x12d676,0x12d6a4},{0x148a06,0x148a2d},
    {0x12d6a4,0x12d6a7},{0x12d6e0,0x12d6fb},{0x12d6f9,0x12d6fb},
    {0x151a1f,0x151a74},
    {0x153d83,0x153dd4},{0x153dd4,0x153def},{0x153def,0x153e45},
    {0x153e45,0x153e47},{0x153e47,0x153e4e},{0x153e4e,0x153e57},
    {0x119110,0x119125},{0x119125,0x119128},{0x12cca0,0x12cd43},
    {0x148864,0x148888},{0x148888,0x148892},{0x148892,0x1488a2},
    {0x1488a2,0x1488b7},{0x1488b7,0x1488db},{0x1488ca,0x1488db},
    {0x12e888,0x12e8a3},
    {0x12d6fb,0x12d712},{0x12d712,0x12d734},{0x12d734,0x12d77c},
    {0x12d77c,0x12d7bc},{0x12d7bc,0x12d8cb},{0x12d795,0x12d7bc},
    {0x12cf72,0x12cf77},{0x12cf77,0x12cf7d},{0x12cf17,0x12cf2a},
    {0x12cf2a,0x12cf72},{0x148944,0x148963},{0x148963,0x148989},
    {0x148989,0x148992},{0x132570,0x132583},{0x13256f,0x132570},
    {0x12ce2f,0x12ce37},{0x12ce37,0x12ce41},{0x12ce41,0x12ce51},
    {0x12ce51,0x12ce61},{0x12ce3d,0x12ce41},{0x12ce4d,0x12ce51}
};
}

int main(int argc,char** argv) try {
    if(argc!=3) return 2;
    const auto images=initializer_images(argv[1]);
    const auto& code=images.at(0);
    std::ostringstream source,table;
    source<<"#include \"initializers.hpp\"\n";
    for(auto r:ranges) {
        if(r.start>=r.end || r.end>code.bytes.size()) throw std::runtime_error("Invalid range");
        const auto name="entry_"+std::to_string(r.start);
        source<<emit_fragment({code.bytes.begin()+r.start,code.bytes.begin()+r.end},name);
        table<<"{"<<code.object.base+r.start<<","<<name<<"},\n";
    }
    source<<"FragmentTable initializer_table() {return {\n"<<table.str()<<"};}\n";
    std::ofstream out;
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.open(argv[2]);
    out<<source.str();
    out.close();
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
