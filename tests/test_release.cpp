// Finds the newest release in GitHub's list, and takes a file out of a zip.
#include "release.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace {
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(1);
}

std::string asset(const std::string& name, const std::string& state = "uploaded") {
    return R"({"name":")" + name + R"(","state":")" + state + R"(","size":1234,"digest":"sha256:ab12","uploader":{"id":-1.5e3,"site_admin":false},"browser_download_url":"https://example.com/)" + name + "\"}";
}
std::string entry(const std::string& tag, const std::string& assets, const std::string& flags = R"("draft":false,"prerelease":false)") {
    return R"({"tag_name":")" + tag + "\"," + flags + R"(, "body":"a \"quoted\" [text] {\u00e8}\r\n\\", "none":null, "empty":[], "assets" : [ )" + assets + " ]}";
}

// "program" says "hello hello hello hello" and is packed, "plain" is not.
const std::vector<std::uint8_t>& zip() {
    static const auto bytes = [] {
        std::vector<std::uint8_t> out;
        const auto number = [&](std::size_t value, int size) {
            for (int i = 0; i < size; ++i) out.push_back(static_cast<std::uint8_t>(value >> 8 * i));
        };
        const auto text = [&](const std::string& value) { out.insert(out.end(), value.begin(), value.end()); };
        const struct {
            std::string name, data;
            unsigned method, size;
        } files[] = {{"plain", "as it is", 0, 8}, {"program", std::string("\xcb\x48\xcd\xc9\xc9\x57\xc8\x40\x27\x01", 10), 8, 23}};
        std::size_t places[2], i = 0;
        for (const auto& file : files) {
            places[i++] = out.size();
            number(0x04034b50, 4), number(20, 2), number(0, 2), number(file.method, 2), number(0, 8), number(file.data.size(), 4), number(file.size, 4), number(file.name.size(), 2), number(3, 2);
            text(file.name + "xyz" + file.data);
        }
        const auto list = out.size();
        i = 0;
        for (const auto& file : files) {
            number(0x02014b50, 4), number(20, 2), number(20, 2), number(0, 2), number(file.method, 2), number(0, 8), number(file.data.size(), 4), number(file.size, 4), number(file.name.size(), 2);
            number(0, 12), number(places[i++], 4);
            text(file.name);
        }
        const auto end = out.size();
        number(0x06054b50, 4), number(0, 4), number(2, 2), number(2, 2), number(end - list, 4), number(list, 4), number(0, 2);
        return out;
    }();
    return bytes;
}
template <class Work>
bool fails(Work work) {
    try {
        work();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}
}

int main() {
    using release::is_newer;
    check(is_newer("0.10.5", "0.10.0") && is_newer("0.10.0", "0.9.2") && is_newer("v1.0", "0.99.9") && is_newer("0.10.0.1", "0.10"), "newer versions");
    check(!is_newer("0.10.5", "0.10.5") && !is_newer("0.9", "0.9.0") && !is_newer("0.9.0", "0.9") && !is_newer("0.9.9", "0.10.0"), "not newer");
    for (const char* name : {"hd-movies", "", "1.", ".1", "1..2", "0.11-beta", "RTBETA", "1.0 RT", "9999999.0"}) check(!is_newer(name, "0.1") && !is_newer("1.0", name), name);

    const auto both = [](const std::string& version) { return asset("Game-" + version + "-Linux-x64.appimage") + "," + asset("Game-" + version + "-Windows-x64.zip") + "," + asset("f1-hd.dat"); };
    const auto list = "[" + entry("hd-movies", asset("f1-film.dat")) + "," + entry("0.11.0", asset("f1-hd.dat")) + "," + entry("0.10.6", both("0.10.6")) + "," + entry("0.10.7", both("0.10.7")) + ",\n" +
                      entry("0.12.0", both("0.12.0"), R"("draft":true,"prerelease":false)") + "," + entry("0.13.0", both("0.13.0"), R"("draft":false,"prerelease":true)") + "," +
                      entry("0.14.0", asset("Game-0.14.0-Linux-x64.AppImage", "new")) + "]";
    const auto linux_one = release::newest(list, "0.10.5", false), windows_one = release::newest(list, "0.10.5", true);
    check(linux_one && linux_one->version == "0.10.7" && linux_one->url == "https://example.com/Game-0.10.7-Linux-x64.appimage" && linux_one->size == 1234 && linux_one->sha256 == "ab12", "the newest for Linux");
    check(windows_one && windows_one->url == "https://example.com/Game-0.10.7-Windows-x64.zip", "the newest for Windows");
    check(!release::newest(list, "0.10.7", false) && !release::newest(list, "RTBETA", false) && !release::newest("[]", "0.1", false), "nothing newer");
    for (const char* text : {"", "[", "[{\"a\":1]", "[\"a", "[] x", "{\"a\"}", "[\"\\u12"}) check(fails([&] { release::newest(text, "0.1", false); }), text);
    check(fails([] { release::newest(std::string(100000, '['), "0.1", false); }), "endless lists");

    check(linux_one->notes.size() == 2 && linux_one->notes[0].version == "0.10.7" && linux_one->notes[1].version == "0.10.6", "the notes of all newer versions, up to that one");
    check(linux_one->notes[0].text == "a \"quoted\" [text] {\xc3\xa8}\r\n\\", "the text of a release");
    check(release::newest("[" + entry("1.0", asset("a-Linux-x64.AppImage") + "], \"body\": \"\\ud83c\\udfc1\\u20ac\\u003c\", \"more\": [") + "]", "0.1", false)->notes[0].text == "\xf0\x9f\x8f\x81\xe2\x82\xac<", "characters by number");

    const auto files = "[" + entry("0.10.7", asset("f1-hd.dat")) + "," + entry("hd-movies", asset("f1-hd.dat")) + "," + entry("0.10.6", asset("Game-0.10.6-Linux-x64.AppImage")) + "," + entry("0.10.5", asset("f1-hd-english.dat") + "," + asset("f1-hd.dat")) + "," + entry("0.10.4", asset("f1-hd.dat")) + "]";
    const auto at = [&](const std::string& now) {
        const auto found = release::with_file(files, now, "f1-hd.dat");
        return found ? found->version : "";
    };
    check(at("0.10.7") == "0.10.7" && at("0.10.6") == "0.10.5" && at("0.10.4") == "0.10.4" && at("0.10.3").empty() && at("RTBETA").empty(), "the graphics of a version");

    using release::Line;
    const auto is = [](const std::vector<Line>& lines, const std::vector<Line>& wanted) {
        return lines.size() == wanted.size() && std::equal(lines.begin(), lines.end(), wanted.begin(), [](const Line& a, const Line& b) { return a.kind == b.kind && a.words == b.words; });
    };
    const std::string ours = "# \xf0\x9f\x8f\x81 Game 1.0\r\n**Italiano** \xc2\xb7 [English below](#english)\r\n## \xe2\x9c\xa8 Novit\xc3\xa0\r\n### Salvataggi **F10**\r\n- \r\n**Linux**: si aprono\r\n  ancora.\r\n- `due`\r\n\r\nTesto <b>semplice</b> 2 * 3.\r\n## Installazione\r\n1. Apri\r\n"
                             "---\r\n<a id=\"english\"></a>\r\n# English\r\n## What's new\r\n1. One\r\n```sh\r\n# code\r\n```\r\n| a | b |\r\n> [!NOTE]\r\n> Boxed [link](https://example.com)\r\n## Install\r\nText";
    check(is(release::whats_new(ours, true), {{Line::heading, "Salvataggi F10"}, {Line::point, "Linux: si aprono ancora."}, {Line::point, "due"}, {Line::text, "Testo semplice 2 * 3."}}), "what is new in Italian");
    check(is(release::whats_new(ours, false), {{Line::point, "One"}, {Line::text, "Boxed link"}}), "what is new in English");
    check(is(release::whats_new("Only this\n* and that", false), {{Line::text, "Only this"}, {Line::point, "and that"}}), "a text without headings");
    for (const char* text : {"", "#", "- ", "[", "[a](", "<b", "\xf0", "\xe2\x9c", "\\", "```", ">", "1."}) check(release::whats_new(text, true).size() <= 1, "an odd text");

    const auto text = [](const std::vector<std::uint8_t>& bytes) { return std::string(bytes.begin(), bytes.end()); };
    check(text(release::unzip(zip(), "program")) == "hello hello hello hello", "a packed file");
    check(text(release::unzip(zip(), "plain")) == "as it is", "a plain file");
    check(fails([] { release::unzip(zip(), "other"); }), "a file that is not there");
    for (std::size_t size = 0; size < zip().size(); ++size) check(fails([&] { release::unzip({zip().begin(), zip().begin() + static_cast<std::ptrdiff_t>(size)}, "program"); }), "a cut zip");
    std::puts("release tests passed");
}
