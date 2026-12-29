#include "convert.hpp"
#include "corrections.hpp"
#include "tools.hpp"

#include <fstream>
#include <future>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
void write(const fs::path& path, const void* data, std::size_t size) {
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out.flush()) throw std::runtime_error("Cannot write to the temporary folder. Is the disk full?");
}
void write(const fs::path& folder, const TextFiles& files) {
    for (const auto& [name, contents] : files) write(folder / name, contents.data(), contents.size());
}
}

recomp::Bytes convert(const recomp::Bytes& program, const TextFiles& hints, const TextFiles& includes, const fs::path& work,
                      const std::atomic<bool>& cancel) {
    // SR reads its hints from, and writes its output to, the current folder.
    const auto from = work / "sr", to = work / "nasm";
    fs::create_directory(from);
    fs::create_directory(to);
    auto files = hints;
    Corrections corrections(files["corrections.sci"]);
    files.erase("corrections.sci");
    auto& aliases = files["global_aliases.sci"];
    if (!aliases.empty() && aliases.back() != '\n') aliases += '\n';
    aliases += corrections.aliases(aliases);
    write(from, files);
    write(from / "program.exe", program.data(), program.size());
    tools::run("sr", {"program.exe", "program.asm"}, from, cancel);

    write(to, includes);
    for (const auto& entry : fs::directory_iterator(from)) {
        if (entry.path().extension() != ".inc") continue;
        std::ifstream in(entry.path());
        std::ostringstream out;
        near_jumps(in, out);
        if (in.bad()) throw std::runtime_error("Cannot read from the temporary folder");
        const auto part = corrections.apply(out.str());
        write(to / entry.path().filename(), part.data(), part.size());
    }

    // The corrections come first, because their sizes are needed in the code.
    std::ifstream in(from / "program.asm");
    std::string program_file{std::istreambuf_iterator<char>(in), {}};
    const std::string last_include = "%include \"macros.inc\"\n";
    const auto start = program_file.find(last_include);
    if (start == std::string::npos) throw std::runtime_error("Unexpected output of SR");
    const auto section = corrections.section();
    if (!section.empty())
        program_file.insert(start + last_include.size(), "section corrections progbits alloc exec nowrite align=16\n" + section);
    write(to / "program.asm", program_file.data(), program_file.size());
    // The code is the same for Linux and Windows, so ELF does for both.
    tools::run("nasm", {"-felf64", "-O1", "-w+orphan-labels", "-w-number-overflow", "program.asm", "-o", "program.o"}, to, cancel);
    return recomp::read_file(to / "program.o");
}

recomp::GameImage convert_game(const recomp::Bytes& program, const recomp::Bytes& resources, const TextFiles& program_hints,
                               const TextFiles& driver_hints, const TextFiles& includes, const fs::path& work, const std::atomic<bool>& cancel) {
    fs::create_directory(work / "f1");
    fs::create_directory(work / "drivers");
    auto drivers = std::async(std::launch::async, [&] { return convert(link_drivers(resources), driver_hints, includes, work / "drivers", cancel); });
    const auto game = convert(program, program_hints, includes, work / "f1", cancel);
    return link({game, drivers.get()});
}
