// Games saved with F10 only load when the converted game is where it was. The
// real check needs the disc: convert-game does it. This one needs only the
// repository, and notices changes to the hints that move code.
#include "recomp/le.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>

int main(int, char** arguments) {
    // As in version 0.9.1.
    const struct { const char *folder, *hash; } known[] = {
        {"f1", "52ac83076d135c3f89d85f1fd3758e44cbafe5726bc3212fbe371139e299e1e7"},
        {"f1-english", "722948615525aa0fc53d6f85d4ed9b8b9997b3bb210c6d865456daae46a9c66b"},
        {"drivers", "07bf417391cc0abf8bb82f9fcc6455167fc0fc6441eda32414c6622fedd141a7"},
    };
    int result = 0;
    for (const auto& [folder, hash] : known) {
        recomp::Bytes all;
        for (const char* name : {"SR.cfg", "fixup_do_not_interpret_as_code.sci", "fixup_interpret_as_code.sci", "instruction_replacements.sci"}) {
            auto file = recomp::read_file(std::filesystem::path(arguments[1]) / folder / name);
            file.erase(std::remove(file.begin(), file.end(), '\r'), file.end()); // from Git on Windows
            all.insert(all.end(), file.begin(), file.end());
        }
        if (const auto found = recomp::sha256(all); found != hash) {
            std::fprintf(stderr, "hints/%s changed (%s). Saved games of earlier versions would no longer load: put changes to the code into corrections.sci.\n", folder, found.c_str());
            result = 1;
        }
    }
    return result;
}
