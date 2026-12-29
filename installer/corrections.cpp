#include "corrections.hpp"

#include <cstdio>
#include <set>
#include <sstream>
#include <stdexcept>

namespace {
bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

std::string label(std::uint32_t address) {
    char name[16];
    std::snprintf(name, sizeof name, "loc_%X", static_cast<unsigned>(address));
    return name;
}

[[noreturn]] void fail(std::uint32_t address, const std::string& why) { throw std::runtime_error("Correction at " + label(address) + ": " + why); }
}

Corrections::Corrections(const std::string& hints) {
    std::istringstream in(hints);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        unsigned address = 0, length = 0;
        int text = 0;
        if (std::sscanf(line.c_str(), "loc_%X,%u,%n", &address, &length, &text) != 2 || !text || !length) throw std::runtime_error("Not a correction: " + line);
        Correction correction{address + length, {}};
        std::istringstream parts(line.substr(static_cast<std::size_t>(text)));
        for (std::string part; std::getline(parts, part, '|');) {
            // A game saved while such a function runs would have an address in
            // our section, which is different in each version.
            if (starts_with(part, "CALL ") && !starts_with(part, "CALL x86_int")) fail(address, "it may only call the runtime");
            correction.lines.push_back(part);
        }
        if (!all_.empty() && address < all_.rbegin()->second.end) fail(address, "the addresses must ascend and not overlap");
        all_.emplace(address, std::move(correction));
    }
}

std::string Corrections::aliases(const std::string& existing) const {
    std::set<std::uint32_t> places;
    for (const auto& [address, correction] : all_) places.insert({address, correction.end});
    std::istringstream in(existing);
    for (std::string line; std::getline(in, line);) {
        unsigned address = 0;
        if (std::sscanf(line.c_str(), "loc_%X,", &address) == 1) places.erase(address); // it has a label already
    }
    std::string lines;
    for (const auto address : places) lines += label(address) + ",place_" + label(address) + "\n";
    return lines;
}

std::string Corrections::apply(const std::string& part) {
    if (all_.empty()) return part;
    std::map<std::string, std::uint32_t> starts;
    for (const auto& [address, correction] : all_) starts[label(address) + ":"] = address;
    std::istringstream in(part);
    std::ostringstream out;
    for (std::string line; std::getline(in, line);) {
        // One may begin where another ends.
        for (auto start = starts.find(line); start != starts.end(); start = starts.find(line)) {
            const auto address = start->second;
            auto& correction = all_.at(address);
            out << line << '\n';
            std::string original;
            const auto end = label(correction.end);
            bool found = false;
            while (!found && std::getline(in, line)) {
                if (line == "place_" + end + ":") out << line << '\n';
                else if (line == end + ":") found = true;
                else if (!line.empty() && line.back() == ':') fail(address, "something jumps to the middle of it");
                else if (starts_with(line, "j") || starts_with(line, "CALL ") || starts_with(line, "RET") || starts_with(line, "ACTION_")) fail(address, "it cannot take the place of jumps and calls");
                else original += line + '\n';
            }
            if (!found) fail(address, "no instruction begins at its end");

            const auto name = label(address);
            section_ += "corrected_" + name + ":\n";
            for (const auto& each : correction.lines) section_ += starts_with(each, "ORIGINAL") ? original : each + '\n';
            section_ += "jmp near " + end + "\n";
            // Not run, only measured.
            section_ += "original_" + name + ":\n" + original + "original_end_" + name + ":\n";
            out << "jmp near corrected_" << name << "\ntimes (original_end_" << name << " - original_" << name << ") - 5 nop\n";
            correction.applied = true;
        }
        out << line << '\n';
    }
    return out.str();
}

std::string Corrections::section() const {
    for (const auto& [address, correction] : all_)
        if (!correction.applied) fail(address, "no instruction begins there");
    return section_;
}
