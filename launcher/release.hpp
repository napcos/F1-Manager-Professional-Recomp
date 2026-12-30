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
};

// Whether a version such as 0.10.5 comes after another. Never for a name
// that is not made of numbers, such as a beta or the films.
bool is_newer(const std::string& version, const std::string& than);

// The newest release after "now" that has a program for this system, from
// GitHub's list of releases. Drafts and prereleases do not count.
std::optional<Release> newest(const std::string& json, const std::string& now, bool windows);

// One file out of a zip. Throws when it is not there or damaged.
std::vector<std::uint8_t> unzip(const std::vector<std::uint8_t>& zip, const std::string& name);
}
