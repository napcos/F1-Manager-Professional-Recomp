// SR writes every branch with the size it had in the DOS program. The x64
// instructions are longer, so many short branches no longer reach. This
// rewrites them all as near branches. LOOP and JECXZ only exist in the short
// form, so they branch over a near JMP instead.
#include <fstream>
#include <iostream>
#include <string>

namespace {
bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

std::string rewrite(const std::string& line, unsigned& serial) {
    const auto space = line.find(' ');
    if (space == std::string::npos) return line;
    const std::string first = line.substr(0, space);
    if (first == "a32") {
        const auto end = line.find(' ', space + 1);
        const std::string op = line.substr(space + 1, end == std::string::npos ? end : end - space - 1);
        if (end == std::string::npos || (!starts_with(op, "loop") && op != "jecxz")) return line;
        std::string target = line.substr(end + 1);
        if (starts_with(target, "short ")) target.erase(0, 6);
        const std::string id = std::to_string(serial++);
        return "a32 " + op + " near_taken_" + id + "\njmp short near_next_" + id + "\nnear_taken_" + id +
               ":\njmp near " + target + "\nnear_next_" + id + ":";
    }
    if (first.size() > 1 && first[0] == 'j' && line.compare(space + 1, 6, "short ") == 0)
        return first + " near " + line.substr(space + 7);
    return line;
}
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: near-jumps <input.inc> <output.inc>\n";
        return 2;
    }
    std::ifstream in(argv[1]);
    std::ofstream out(argv[2]);
    if (!in || !out) {
        std::cerr << "Cannot open " << (in ? argv[2] : argv[1]) << "\n";
        return 1;
    }
    unsigned serial = 0;
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out << rewrite(line, serial) << '\n';
    }
    out.flush();
    return in.bad() || !out ? 1 : 0;
}
