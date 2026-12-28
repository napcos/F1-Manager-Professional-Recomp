#pragma once
#include "recomp/dispatch.hpp"
#include "recomp/le.hpp"

// Addresses in this probe are specific to one LE layout.
inline std::vector<recomp::Image> initializer_images(const char* path) {
    auto data=recomp::read_file(path);
    if(recomp::sha256(data)!="7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25")
        throw std::runtime_error("Unsupported executable for initializer probe");
    return recomp::load_relocated(data,{8,16,24});
}
recomp::x86::FragmentTable initializer_table();
