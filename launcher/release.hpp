#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// What the launcher has to understand of a release on GitHub.
namespace release {
struct Release {
    std::string version, url;
    std::string sha256; // lower case, or empty when GitHub does not tell
    std::uint64_t size = 0;
    // What the release and those before it say about themselves, up to the
    // version that is asked for. The newest comes first.
    struct Notes {
        std::string version, text; // Markdown
    };
    std::vector<Notes> notes;
};

// The part of a release's text that says what is new, in this language when it
// has both, without Markdown and without the pictures that our font lacks.
struct Line {
    enum Kind { text, heading, point } kind;
    std::string words;
};
std::vector<Line> whats_new(const std::string& markdown, bool italian);

// Whether a version such as 0.10.5 comes after another. Never for a name
// that is not made of numbers, such as a beta or the films.
bool is_newer(const std::string& version, const std::string& than);

// The newest release after "now" that has a program for this system, from
// GitHub's list of releases. Drafts and prereleases do not count.
std::optional<Release> newest(const std::string& json, const std::string& now, bool windows);

// The newest release up to this version that has a file of this name.
std::optional<Release> with_file(const std::string& json, const std::string& now, const std::string& name);

// One file out of a zip. Throws when it is not there or damaged.
std::vector<std::uint8_t> unzip(const std::vector<std::uint8_t>& zip, const std::string& name);
}
