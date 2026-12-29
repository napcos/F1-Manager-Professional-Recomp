#include "edition.hpp"

#include "recomp/language.hpp"
#include "recomp/le.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <string>

using recomp::tr;
namespace {
struct Known {
    Edition edition;
    const char *hints, *program_hash;
    const char* data; // a file whose name has the language in it
    const char* layout; // see layout_of; that of version 0.9.1, not to be changed
};
constexpr Known known[] = {
    {Edition::italian, "f1", "7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25", "F1_I.RSC", "d26f40d783b3aac4c6e8012db6746181f2c991d5ac3719971e156f6a51ab80cd"},
    {Edition::english, "f1-english", "30e5ae68e4a0592f709a4a9b918d2d2315a05ad663494ceedb3c43aa66891ccb", "F1_E.RSC", "83725fb3c79949bf3751a828ab3024fe2e10ccc36763d44a1c0ce8620de8c917"},
};
constexpr char resources_hash[] = "1cfb0bebf34e4a8ace34515cca78b081a6aee714afb4b3e2f729b065dd7e8d95";

// Where the code and the data are, and the data itself: it has pointers to most
// functions, so it changes when code moves.
std::string layout_of(const recomp::GameImage& image) {
    std::vector<std::uint8_t> all;
    const auto number = [&](std::size_t v) {
        for (int i = 0; i < 4; ++i) all.push_back(static_cast<std::uint8_t>(v >> 8 * i));
    };
    for (const auto& segment : image.segments) {
        if (segment.address >= recomp::GameImage::corrections && segment.address < recomp::GameImage::entries) continue;
        number(segment.address), number(segment.bytes.size());
        if (segment.address >= recomp::GameImage::data) all.insert(all.end(), segment.bytes.begin(), segment.bytes.end());
    }
    return recomp::sha256(all);
}
}

Game recognize(DiscSource& disc) {
    Game game{Edition::italian, disc.read("F1.EXE"), disc.read("3D.RSC")};
    if (game.program.empty() || game.resources.empty()) throw std::runtime_error(tr("Questo disco non è F1 Manager Professional", "This disc is not F1 Manager Professional"));
    const auto language = std::find_if(std::begin(known), std::end(known), [&](const Known& k) { return disc.has(k.data); });
    if (language == std::end(known)) throw std::runtime_error(tr("Lingua del disco non supportata: serve il disco italiano o inglese", "The language of this disc is not supported: use the Italian or the English one"));
    if (recomp::sha256(game.program) != language->program_hash || recomp::sha256(game.resources) != resources_hash)
        throw std::runtime_error(tr("Questa versione di F1 Manager Professional non è supportata", "This version of F1 Manager Professional is not supported"));
    game.edition = language->edition;
    return game;
}

const char* hints_of(Edition edition) {
    return std::find_if(std::begin(known), std::end(known), [&](const Known& k) { return k.edition == edition; })->hints;
}

bool keeps_saved_games(Edition edition, const recomp::GameImage& image) {
    return std::find_if(std::begin(known), std::end(known), [&](const Known& k) { return k.edition == edition; })->layout == layout_of(image);
}
