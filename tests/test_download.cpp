// Finds the graphics in a list of releases like GitHub's, and checks the sums
// of data that comes in pieces.
#include "download.hpp"
#include "recomp/le.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(1);
}
const std::string base = "https://github.com/napcos/F1-Manager-Professional-Recomp/releases/download/";
std::string asset(const std::string& version, const std::string& name, const std::string& size, const std::string& digest, const std::string& from = base) {
    return R"({"name":")" + name + R"(","uploader":{"login":"x"},"size":)" + size + R"(,"digest":)" + digest + R"(,"browser_download_url":")" + from + version + "/" + name + "\"}";
}
std::string release(const std::string& version, bool early, const std::string& assets, const std::string& text = "") {
    return R"({"tag_name":")" + version + R"(","prerelease":)" + (early ? "true" : "false") + R"(,"assets":[)" + assets + R"(],"body":")" + text + "\"}";
}
}

int main() {
    const auto launcher = asset("0.9", "f1-launcher.zip", "7", "\"sha256:77\"");
    const auto list = "[" + release("0.10-test", true, asset("0.10-test", "f1-hd.dat", "9", "\"sha256:99\"")) + "," + release("0.9", false, launcher, R"(see \"browser_download_url\":\"f1-hd.dat\")") + "," +
                      release("0.8", false, asset("0.8", "f1-hd-english.dat", "5", "\"sha256:55\"") + "," + asset("0.8", "f1-hd.dat", "6", "null")) + "," +
                      release("0.7", false, asset("0.7", "f1-hd-english.dat", "4", "\"sha256:44\"")) + "]";
    const auto english = download::newest(list, download::file_name(Edition::english));
    check(english.version == "0.8" && english.size == 5 && english.hash == "55" && english.url == base + "0.8/f1-hd-english.dat", "the English file");
    const auto italian = download::newest(list, download::file_name(Edition::italian));
    check(italian.version == "0.8" && italian.size == 6 && italian.hash.empty(), "the Italian file, without a sum");
    check(download::newest("[" + release("1", false, asset("1", "f1-hd.dat", "5", "null", "https://example.com/")) + "]", "f1-hd.dat").url.empty(), "files from elsewhere are refused");
    check(download::newest("[]", "f1-hd.dat").url.empty() && download::newest("{\"message\":\"no\"}", "f1-hd.dat").url.empty(), "no releases");
    check(download::newest(list.substr(0, list.find("0.8/f1-hd-english") - 3), "f1-hd-english.dat").url.empty(), "a list that was cut off");

    check(recomp::sha256({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "the sum of nothing");
    recomp::Sha256 pieces;
    const std::string a(1000, 'a');
    for (std::size_t sent = 0, size = 1; sent < 1000000; size = size * 7 % 1000 + 1) {
        const auto part = std::min(size, 1000000 - sent);
        pieces.add(a.data(), part);
        sent += part;
    }
    check(pieces.finish() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", "the sum of a million letters");
}
