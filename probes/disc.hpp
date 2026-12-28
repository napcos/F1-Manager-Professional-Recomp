#pragma once
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace probe {
// Read only the primary ISO 9660 directory tree for the startup file.
// Guest strings are never passed to the host filesystem.
class Disc {
    using Bytes=std::vector<std::uint8_t>;
    struct Extent {std::uint64_t offset=0,size=0;};

    std::uint64_t length=0;
    static constexpr unsigned block=2048;
    static unsigned le32(const std::uint8_t* p) {
        return p[0]|(unsigned(p[1])<<8)|(unsigned(p[2])<<16)|(unsigned(p[3])<<24);
    }
    Extent extent(const std::uint8_t* p) const {
        const auto start=(std::uint64_t(le32(p+2))+p[1])*block;
        const auto size=le32(p+10);
        if(start>length || size>length-start) throw std::runtime_error("Invalid ISO extent");
        return {start,size};
    }
    Bytes read(std::istream& input,Extent e) {
        if(e.size>16*1024*1024 || e.offset>length || e.size>length-e.offset)
            throw std::runtime_error("Invalid ISO directory");
        Bytes bytes(static_cast<std::size_t>(e.size));
        input.seekg(static_cast<std::streamoff>(e.offset));
        if(!input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(e.size)))
            throw std::runtime_error("Short ISO read");
        return bytes;
    }
    Extent find(std::istream& input,Extent dir,const std::string& name,bool directory) {
        const auto bytes=read(input,dir);
        for(std::size_t i=0;i<bytes.size();) {
            const auto* p=bytes.data()+i;
            if(!*p) {i+=block-i%block;continue;}
            if(*p<34 || *p>bytes.size()-i || *p>block-i%block || p[32]>*p-33)
                throw std::runtime_error("Invalid ISO record");
            std::string id(reinterpret_cast<const char*>(p+33),p[32]);
            if(!directory && id.size()>2 && id.substr(id.size()-2)==";1") id.resize(id.size()-2);
            if(id==name && bool(p[25]&2)==directory) return extent(p);
            i+=*p;
        }
        return {};
    }
public:
    unsigned sectors=0;
    bool movie=false;
    void load(const char* path) {
        std::ifstream input(path,std::ios::binary);
        load(input);
    }
    void load(std::istream& input) {
        sectors=0;
        movie=false;
        input.seekg(0,std::ios::end);
        const auto end=input.tellg();
        if(end<=0) throw std::runtime_error("Cannot open ISO");
        length=static_cast<std::uint64_t>(end);
        if(length%block || length/block>=100*60*75-150)
            throw std::runtime_error("Expected a single data-track CD image");
        const auto pvd=read(input,{16*block,block});
        if(pvd[0]!=1 || std::string(pvd.begin()+1,pvd.begin()+6)!="CD001" ||
           pvd[6]!=1 || pvd[128]!=0 || pvd[129]!=8 || pvd[156]<34)
            throw std::runtime_error("Unsupported ISO primary descriptor");
        const auto dir=find(input,extent(pvd.data()+156),"MOVIE",true);
        movie=dir.size && find(input,dir,"WON.MOV",false).size;
        sectors=static_cast<unsigned>(length/block);
    }
};
}
