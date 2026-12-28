#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
// Not from windows.h, whose macros (such as "small") would reach every file.
extern "C" __declspec(dllimport) unsigned short __stdcall GetUserDefaultUILanguage();
#endif

namespace recomp {
// The launcher, its editor and the game's F10 menu speak two languages. Both
// texts stand side by side in the code.
enum class Language { italian, english };
inline Language language = Language::italian;

inline const char* tr(const char* italian, const char* english) { return language == Language::italian ? italian : english; }
struct Text {
    const char *italian, *english;
    const char* get() const { return tr(italian, english); }
};

// A number with a mark between the thousands.
inline std::string with_marks(int value) {
    auto text = std::to_string(value);
    for (int at = static_cast<int>(text.size()) - 3; at > (value < 0 ? 1 : 0); at -= 3) text.insert(static_cast<std::size_t>(at), tr(".", ","));
    return text;
}

// Italian on an Italian system, otherwise English.
inline Language system_language() {
#ifdef _WIN32
    return (GetUserDefaultUILanguage() & 0x3ff) == 0x10 ? Language::italian : Language::english;
#else
    for (const char* name : {"LC_ALL", "LC_MESSAGES", "LANG"})
        if (const char* value = std::getenv(name); value && *value) return std::string(value).compare(0, 2, "it") == 0 ? Language::italian : Language::english;
    return Language::english;
#endif
}

inline const char* language_code() { return tr("it", "en"); }
inline Language language_of(const std::string& code) { return code == "it" ? Language::italian : code == "en" ? Language::english : system_language(); }

// The game keeps its language in a file, which the launcher can write too.
inline std::filesystem::path language_file(const std::filesystem::path& data) { return data / "menu" / "lingua.txt"; }
inline void read_language(const std::filesystem::path& data) {
    std::string code;
    std::ifstream(language_file(data)) >> code;
    language = language_of(code);
}
inline bool write_language(const std::filesystem::path& data) {
    std::error_code error;
    std::filesystem::create_directories(data / "menu", error);
    std::ofstream out(language_file(data));
    out << language_code() << "\n";
    out.close();
    return !out.fail();
}
}
