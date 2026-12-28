#include "recomp/attachment.hpp"
#include "recomp/disc.hpp"
#include <sstream>
int main() {
    constexpr unsigned sector=2048;
    std::string bytes(20*sector,0);
    const auto p=16*sector;
    bytes.replace(p,7,"\x01" "CD001" "\x01");
    bytes[p+129]=8;
    auto record=[&](unsigned pos,unsigned block,const std::string& id,bool dir) {
        bytes[pos]=static_cast<char>(33+id.size());
        bytes[pos+2]=static_cast<char>(block);
        bytes[pos+11]=8;
        bytes[pos+25]=dir?2:0;
        bytes[pos+32]=static_cast<char>(id.size());
        bytes.replace(pos+33,id.size(),id);
    };
    record(p+156,17,std::string(1,0),true);
    record(17*sector,18,"MOVIE",true);
    record(18*sector,19,"WON.MOV;1",false);
    auto load=[&] {
        // As the built program carries it.
        std::ostringstream program;
        program << "program" << bytes;
        recomp::Attachment::write_tail(program, recomp::Attachment::disc, bytes.size());
        std::istringstream input(program.str());
        const auto image=recomp::Attachment::find(input, recomp::Attachment::disc);
        if(image.offset!=7 || image.length!=bytes.size()) return false;
        recomp::Disc disc(input,image.offset,image.length);
        const auto* file=disc.find("movie\\won.mov");
        char data[4]={};
        return file && disc.files().size()==1 && disc.sectors()==20 && !disc.find("MOVIE/LOST.MOV") &&
               disc.read(*file,2046,data,4)==2 && data[0]=='!' && data[1]=='?' &&
               disc.read(*file,2048,data,4)==0;
    };
    std::istringstream plain(bytes);
    if(recomp::Attachment::find(plain, recomp::Attachment::disc).length) return 1;
    bytes[20*sector-2]='!';
    bytes[20*sector-1]='?';
    if(!load()) return 1;
    bytes[18*sector+33]='X';
    if(load()) return 1;
    bytes[18*sector+33]='W';
    bytes[18*sector+2]=20;
    try {load();return 1;} catch(const std::runtime_error&) {}
    bytes[18*sector]=2;
    try {load();return 1;} catch(const std::runtime_error&) {}
    bytes.resize(15*sector);
    try {load();return 1;} catch(const std::runtime_error&) {}
}
