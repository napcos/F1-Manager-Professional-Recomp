#include "recomp/le.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc < 3 || argc > 4) {
        std::cerr << "Usage: le-tool inspect|fixups|records <exe>\n"
                     "       le-tool load|relocate <exe> <output-directory>\n";
        return 2;
    }
    try {
        const std::string command = argv[1];
        if (((command == "load" || command == "relocate") ? argc != 4 : argc != 3) ||
            (command != "inspect" && command != "fixups" && command != "records" && command != "relocate" && command != "load"))
            throw std::runtime_error("Invalid command or arguments");
        const auto data = recomp::read_file(argv[2]);
        if (command == "inspect") {
            const auto h = recomp::inspect(data);
            std::cout << "SHA256: " << recomp::sha256(data)
                      << "\nLE offset: " << h.offset << "\nPages: " << h.pages
                      << "\nPage size: " << h.page_size << "\nEntry object: " << h.entry_object
                      << "\nEntry offset: " << h.entry_offset << "\nStack object: " << h.stack_object
                      << "\nStack offset: " << h.stack_offset << "\n";
            unsigned i=0;
            for (const auto& o:h.objects)
                std::cout << "Object " << ++i << ": base=" << o.base << " size=" << o.size
                          << " flags=" << o.flags << " first_page=" << o.first_page
                          << " pages=" << o.pages << "\n";
        } else if (command == "fixups") {
            std::size_t total=0, nonempty=0;
            for (const auto& p:recomp::fixup_pages(data)) {
                std::cout << "Page " << p.page << ": offset=" << p.offset << " size=" << p.size << "\n";
                total+=p.size; nonempty+=p.size!=0;
            }
            std::cout << "Total record bytes: " << total << "\nNonempty pages: " << nonempty << "\n";
        } else if (command == "records") {
            const auto records = recomp::decode_internal_fixups(data);
            std::size_t sources=0;
            for (const auto& f:records) {
                std::cout << "Page " << f.page << ": record=" << f.file_offset
                          << " size=" << f.encoded_size << " source_type="
                          << unsigned(f.source_type) << " target_flags="
                          << unsigned(f.target_flags) << " target_object=" << f.target_object;
                if (f.target_offset) std::cout << " target_offset=" << *f.target_offset;
                std::cout << " sources=";
                for (auto offset:f.source_offsets) std::cout << " " << offset;
                std::cout << "\n";
                sources+=f.source_offsets.size();
            }
            std::cout << "Records: " << records.size() << "\nSource locations: " << sources << "\n";
        } else {
            const auto images=command=="relocate"?recomp::load_relocated(data):recomp::load(data);
            const std::filesystem::path dir(argv[3]);
            std::filesystem::create_directories(dir);
            unsigned i=0;
            for (const auto& image:images) {
                const auto path=dir/("object-"+std::to_string(++i)+".bin");
                if (std::filesystem::exists(path)) throw std::runtime_error("Output already exists");
                std::ofstream out(path,std::ios::binary);
                if (!out || !out.write(reinterpret_cast<const char*>(image.bytes.data()),
                                       static_cast<std::streamsize>(image.bytes.size())))
                    throw std::runtime_error("Cannot write object image");
                std::cout << path << ": " << image.bytes.size() << " bytes\n";
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
}
