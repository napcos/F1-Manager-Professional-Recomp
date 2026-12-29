#include "download.hpp"

#include "install.hpp"
#include "new_file.hpp"
#include "recomp/language.hpp"
#include "recomp/le.hpp"
#include "tools.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;
using recomp::tr;
namespace {
constexpr char releases[] = "https://api.github.com/repos/napcos/F1-Manager-Professional-Recomp/releases?per_page=100";
constexpr char files[] = "https://github.com/napcos/F1-Manager-Professional-Recomp/releases/download/";
constexpr char agent[] = "f1-launcher";
constexpr char format[] = "F1MHD002"; // of the graphics that our runtime reads
constexpr std::size_t format_size = sizeof format - 1;

std::runtime_error no_connection(const std::string& why) {
    return std::runtime_error(tr("Non riesco a scaricare da GitHub. Controlla la connessione e riprova.\n", "Cannot download from GitHub. Check your connection and try again.\n") + why);
}
std::runtime_error refused(long status) {
    if (status == 403 || status == 429) return std::runtime_error(tr("GitHub ha ricevuto troppe richieste da questa rete. Riprova fra un'ora.", "GitHub got too many requests from this network. Try again in an hour."));
    return no_connection("HTTP " + std::to_string(status));
}

using Sink = std::function<void(const char*, std::size_t)>;

// Hands over what is at an address, with encryption all the way.
#ifdef _WIN32
class Handle {
public:
    explicit Handle(HINTERNET handle) : handle_(handle) {
        if (!handle) throw no_connection(tr("Errore di Windows ", "Windows error ") + std::to_string(GetLastError()));
    }
    ~Handle() { WinHttpCloseHandle(handle_); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    operator HINTERNET() const { return handle_; }

private:
    HINTERNET handle_;
};

void get(const std::string& url, const Sink& sink, const std::atomic<bool>& cancel) {
    const auto need = [](BOOL done) {
        if (!done) throw no_connection(tr("Errore di Windows ", "Windows error ") + std::to_string(GetLastError()));
    };
    // These addresses are plain ASCII.
    const std::wstring address(url.begin(), url.end());
    const auto host_at = address.find(L"://") + 3, path_at = address.find(L'/', host_at);
    const std::wstring name(agent, agent + std::strlen(agent));
    HINTERNET opened = WinHttpOpen(name.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!opened) opened = WinHttpOpen(name.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); // before Windows 8.1
    const Handle session(opened);
    WinHttpSetTimeouts(session, 15000, 15000, 30000, 30000);
    const Handle connection(WinHttpConnect(session, address.substr(host_at, path_at - host_at).c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    const Handle request(WinHttpOpenRequest(connection, L"GET", address.c_str() + path_at, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    need(WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)); // follows only to other https addresses
    need(WinHttpReceiveResponse(request, nullptr));
    DWORD status = 0, size = sizeof status;
    need(WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX));
    if (status != 200) throw refused(static_cast<long>(status));
    std::vector<char> buffer(1 << 16);
    for (;;) {
        if (cancel) throw tools::Cancelled();
        DWORD got = 0;
        need(WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), &got));
        if (!got) return;
        sink(buffer.data(), got);
    }
}
#else
// The system's libcurl, found when it is needed, so that the launcher also
// starts without it and uses the system's certificates. The numbers are part of
// libcurl's stable interface (curl/curl.h).
struct Curl {
    void* library = nullptr;
    void* (*easy_init)() = nullptr;
    int (*easy_setopt)(void*, int, ...) = nullptr;
    int (*easy_perform)(void*) = nullptr;
    int (*easy_getinfo)(void*, int, ...) = nullptr;
    void (*easy_cleanup)(void*) = nullptr;
    const char* (*easy_strerror)(int) = nullptr;

    Curl() {
        for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4"})
            if ((library = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        const auto find = [this](auto& function, const char* name) {
            if (library) function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(dlsym(library, name));
            if (!function) throw std::runtime_error(tr("Per scaricare serve libcurl: installa il pacchetto curl (su Arch) o libcurl4 (su Ubuntu)", "Downloading needs libcurl: install the package curl (on Arch) or libcurl4 (on Ubuntu)"));
        };
        find(easy_init, "curl_easy_init");
        find(easy_setopt, "curl_easy_setopt");
        find(easy_perform, "curl_easy_perform");
        find(easy_getinfo, "curl_easy_getinfo");
        find(easy_cleanup, "curl_easy_cleanup");
        find(easy_strerror, "curl_easy_strerror");
    }
};
enum Option {
    write_data = 10001, address = 10002, user_agent = 10018, write_function = 20011, progress_function = 20219, progress_data = 10057,
    slow_below = 19, slow_seconds = 20, no_progress = 43, fail_on_error = 45, follow = 52, connect_seconds = 78, no_signal = 99, protocols = 181, redirect_protocols = 182
};
constexpr int response_code = 0x200002;
constexpr long https_only = 2;

struct Transfer {
    const Sink& sink;
    const std::atomic<bool>& cancel;
    std::exception_ptr error; // must not pass through libcurl
};
std::size_t take(char* data, std::size_t one, std::size_t count, void* to) {
    auto& transfer = *static_cast<Transfer*>(to);
    try {
        transfer.sink(data, one * count);
        return one * count;
    } catch (...) {
        transfer.error = std::current_exception();
        return 0;
    }
}
int stop(void* of, long long, long long, long long, long long) { return static_cast<Transfer*>(of)->cancel; }

void get(const std::string& url, const Sink& sink, const std::atomic<bool>& cancel) {
    static const Curl curl;
    const std::unique_ptr<void, void (*)(void*)> handle(curl.easy_init(), curl.easy_cleanup);
    if (!handle) throw no_connection("libcurl");
    Transfer transfer{sink, cancel, nullptr};
    const auto set = [&](Option option, auto value) { curl.easy_setopt(handle.get(), option, value); };
    set(address, url.c_str());
    set(user_agent, agent);
    set(write_function, &take);
    set(write_data, &transfer);
    set(progress_function, &stop);
    set(progress_data, &transfer);
    set(no_progress, 0L);
    set(fail_on_error, 1L);
    set(follow, 1L);
    set(protocols, https_only);
    set(redirect_protocols, https_only);
    set(connect_seconds, 20L);
    set(slow_below, 1L); // gives up after this long without a byte
    set(slow_seconds, 30L);
    set(no_signal, 1L);
    const int result = curl.easy_perform(handle.get());
    if (transfer.error) std::rethrow_exception(transfer.error);
    if (cancel) throw tools::Cancelled();
    long status = 0;
    curl.easy_getinfo(handle.get(), response_code, &status);
    if (status >= 400) throw refused(status);
    if (result) throw no_connection(curl.easy_strerror(result));
}
#endif

// The text or number after the last "name": before "end", if that comes after "start".
std::string value_before(const std::string& list, const char* name, std::size_t start, std::size_t end) {
    const auto key = std::string("\"") + name + "\"";
    const auto found = list.rfind(key, end);
    if (found == std::string::npos || found < start) return {};
    auto at = list.find_first_not_of(" \t\r\n:", found + key.size());
    if (at == std::string::npos) return {};
    const bool text = list[at] == '"';
    at += text;
    return list.substr(at, list.find_first_of(text ? "\"" : ",} \t\r\n", at) - at);
}

bool same(const fs::path& file, const download::Release& release, const std::atomic<bool>& cancel) {
    std::error_code error;
    if (release.hash.empty() || fs::file_size(file, error) != release.size || error) return false;
    std::ifstream in(file, std::ios::binary);
    recomp::Sha256 hash;
    std::vector<char> buffer(1 << 20);
    while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())), in.gcount()) {
        if (cancel) throw tools::Cancelled();
        hash.add(buffer.data(), static_cast<std::size_t>(in.gcount()));
    }
    return hash.finish() == release.hash;
}
}

const char* download::file_name(Edition edition) { return edition == Edition::italian ? "f1-hd.dat" : "f1-hd-english.dat"; }

// Quotes inside texts have a backslash there, so a name in quotes is always a
// name. GitHub puts the address of a file after the rest about it.
download::Release download::newest(const std::string& list, const std::string& file) {
    constexpr char key[] = "\"browser_download_url\"";
    std::size_t before = 0;
    for (auto at = list.find(key); at != std::string::npos; before = at, at = list.find(key, at + 1)) {
        const auto start = list.find_first_not_of(" \t\r\n:", at + sizeof key - 1);
        if (start == std::string::npos) break;
        const auto url = list.substr(start + 1, list.find('"', start + 1) - start - 1);
        const auto name = url.rfind('/');
        if (url.compare(0, sizeof files - 1, files) != 0 || name < sizeof files - 1 || url.substr(name + 1) != file) continue;
        if (value_before(list, "prerelease", 0, at) == "true") continue;
        Release release;
        release.url = url;
        release.version = url.substr(sizeof files - 1, name - (sizeof files - 1));
        release.size = std::strtoull(value_before(list, "size", before, at).c_str(), nullptr, 10);
        const auto digest = value_before(list, "digest", before, at);
        if (digest.compare(0, 7, "sha256:") == 0) release.hash = digest.substr(7);
        return release;
    }
    return {};
}

std::string download::backgrounds(Edition edition, const fs::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report,
                                  const std::atomic<bool>& cancel) {
    report(0, 0);
    std::string list;
    get(releases, [&](const char* data, std::size_t size) { list.append(data, size); }, cancel);
    const auto release = newest(list, file_name(edition));
    if (release.url.empty() || !release.size) throw std::runtime_error(std::string(tr("Nelle release su GitHub non c'è il file ", "The releases on GitHub do not have the file ")) + file_name(edition));

    const auto to = folder / install::backgrounds_name;
    if (same(to, release, cancel)) return release.version;
    std::error_code error;
    fs::create_directories(folder, error);
    if (!fs::is_directory(folder, error)) throw std::runtime_error(tr("Non riesco a creare la cartella di installazione", "Cannot create the installation folder"));
    const auto space = fs::space(folder, error);
    if (!error && space.available < release.size)
        throw std::runtime_error(tr("Nella cartella di installazione servono ", "The installation folder needs ") + std::to_string(release.size / 1000000 + 1) + tr(" MB liberi, ce ne sono ", " MB free, there are ") +
                                 std::to_string(space.available / 1000000));

    const auto incomplete = [] { return std::runtime_error(tr("Il file scaricato non è completo o è rovinato. Riprova.", "The downloaded file is incomplete or damaged. Try again.")); };
    NewFile file(to);
    recomp::Sha256 hash;
    std::string start;
    std::uint64_t done = 0;
    get(release.url, [&](const char* data, std::size_t size) {
        if (start.size() < format_size) {
            start.append(data, std::min(size, format_size - start.size()));
            if (start != std::string(format, start.size()))
                throw std::runtime_error(tr("Questa grafica HD è per un launcher più nuovo. Scaricalo da github.com/napcos/F1-Manager-Professional-Recomp/releases", "These HD graphics are for a newer launcher. Get it from github.com/napcos/F1-Manager-Professional-Recomp/releases"));
        }
        if (done + size > release.size) throw incomplete();
        file.write(data, size);
        hash.add(data, size);
        report(done += size, release.size);
    }, cancel);
    if (done != release.size || (!release.hash.empty() && hash.finish() != release.hash)) throw incomplete();
    file.finish();
    return release.version;
}
