#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Changes to the game's code that leave everything else at its address, so
// that games saved before still fit. The place of the changed instructions
// gets a jump to a section of its own and is filled up to its former size.
//
// Each line of corrections.sci has the address of the first instruction, the
// length of the instructions in the DOS program, and what they become, with
// "|" between lines. ORIGINAL stands for the instructions as they were.
class Corrections {
public:
    explicit Corrections(const std::string& hints);

    // Lines for global_aliases.sci: with a name, SR writes a label.
    std::string aliases(const std::string& existing) const;
    // Puts the jumps into what SR wrote. Call it for each part.
    std::string apply(const std::string& part);
    // The new section, which has to come before those parts. Throws when a
    // correction did not find its place.
    std::string section() const;

private:
    struct Correction {
        std::uint32_t end;
        std::vector<std::string> lines;
        bool applied = false;
    };
    std::map<std::uint32_t, Correction> all_; // by address
    std::string section_;
};
