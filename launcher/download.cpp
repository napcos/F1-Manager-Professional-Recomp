#include "download.hpp"

#include "install.hpp"
#include "new_file.hpp"
#include "recomp/language.hpp"
#include "recomp/le.hpp"
#include "release.hpp"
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
constexpr char agent[] = "f1-launcher";

std::runtime_error no_connection(const std::string& why) {
    return std::runtime_error(tr("Non riesco a scaricare il file. Controlla la connessione e riprova.\n", "Cannot download the file. Check your connection and try again.\n") + why);
}
struct Missing : std::runtime_error {
    using std::runtime_error::runtime_error;
};
[[noreturn]] void refused(long status) {
    if (status == 404) throw Missing(tr("Il file non è più a questo indirizzo.", "The file is no longer at this address."));
    throw no_connection("HTTP " + std::to_string(status));
}

// Gets the size first and says whether the rest is wanted.
using Begin = std::function<bool(std::uint64_t)>;
using Sink = std::function<void(const char*, std::size_t)>;

// Hands over what is at an https address. Returns false when it was not wanted.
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

bool get(const std::string& url, const Begin& begin, const Sink& sink, const std::atomic<bool>& cancel) {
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
    if (status != 200) refused(static_cast<long>(status));
    wchar_t length[32] = {};
    size = sizeof length - sizeof *length;
    // Missing for an answer that is made on the spot.
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length, &size, WINHTTP_NO_HEADER_INDEX)) *length = 0;
    if (!begin(std::wcstoull(length, nullptr, 10))) return false;
    std::vector<char> buffer(1 << 16);
    for (;;) {
        if (cancel) throw tools::Cancelled();
        DWORD got = 0;
        need(WinHttpReadData(request, buffer.data(), static_cast<DWORD>(buffer.size()), &got));
        if (!got) return true;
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

constexpr int expected_size = 0x60000f; // curl_off_t

struct Transfer {
    const Curl& curl;
    void* handle;
    const Begin& begin;
    const Sink& sink;
    const std::atomic<bool>& cancel;
    std::exception_ptr error; // must not pass through libcurl
    bool begun, unwanted;
};
std::size_t take(char* data, std::size_t one, std::size_t count, void* to) {
    auto& transfer = *static_cast<Transfer*>(to);
    try {
        if (!transfer.begun) {
            long long size = -1;
            transfer.curl.easy_getinfo(transfer.handle, expected_size, &size);
            transfer.begun = true;
            transfer.unwanted = !transfer.begin(size < 0 ? 0 : static_cast<std::uint64_t>(size));
        }
        if (transfer.unwanted) return 0; // stops here
        transfer.sink(data, one * count);
        return one * count;
    } catch (...) {
        transfer.error = std::current_exception();
        return 0;
    }
}
int stop(void* of, long long, long long, long long, long long) { return static_cast<Transfer*>(of)->cancel; }

bool get(const std::string& url, const Begin& begin, const Sink& sink, const std::atomic<bool>& cancel) {
    static const Curl curl;
    const std::unique_ptr<void, void (*)(void*)> handle(curl.easy_init(), curl.easy_cleanup);
    if (!handle) throw no_connection("libcurl");
    Transfer transfer{curl, handle.get(), begin, sink, cancel, nullptr, false, false};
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
    if (transfer.unwanted) return false;
    if (cancel) throw tools::Cancelled();
    long status = 0;
    curl.easy_getinfo(handle.get(), response_code, &status);
    if (status >= 400) refused(status);
    if (result) throw no_connection(curl.easy_strerror(result));
    return true;
}
#endif

}

void download::file(const std::string& url, const Sink& sink, const std::atomic<bool>& cancel) {
    get(url, [](std::uint64_t) { return true; }, sink, cancel);
}

std::vector<std::uint8_t> download::whole(const std::string& url, std::size_t limit, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel) {
    std::vector<std::uint8_t> data;
    std::uint64_t all = 0;
    get(url, [&](std::uint64_t size) {
        all = size;
        return true;
    }, [&](const char* part, std::size_t size) {
        if (size > limit - data.size()) throw no_connection(tr("Il file è troppo grande", "The file is too large"));
        data.insert(data.end(), part, part + size);
        report(data.size(), all);
    }, cancel);
    return data;
}

const char* download::link(Edition edition) { return edition == Edition::italian ? F1_HD_ITALIAN_URL : F1_HD_ENGLISH_URL; }

const char* download::films_link() { return F1_FILMS_URL; }

namespace {
struct Wanted {
    std::string link;
    const char *format, *name;
    std::string no_link, wrong;
    std::string sha256 = {}; // when it is known
    bool renew = false;
};
std::string sha256(const fs::path& file, const std::atomic<bool>& cancel) {
    std::ifstream in(file, std::ios::binary);
    recomp::Sha256 sum;
    std::vector<char> buffer(1 << 20);
    while (in) {
        if (cancel) throw tools::Cancelled();
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        sum.add(buffer.data(), static_cast<std::size_t>(in.gcount()));
    }
    return sum.finish();
}
void fetch(const Wanted& wanted, const fs::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel) {
    if (wanted.link.empty()) throw std::runtime_error(wanted.no_link);
    report(0, 0);
    std::error_code error;
    fs::create_directories(folder, error);
    if (!fs::is_directory(folder, error)) throw std::runtime_error(tr("Non riesco a creare la cartella di installazione", "Cannot create the installation folder"));
    const auto to = folder / wanted.name;
    const std::string format = wanted.format;

    std::unique_ptr<NewFile> file;
    std::string start;
    std::uint64_t done = 0, all = 0;
    recomp::Sha256 sum;
    const auto begin = [&](std::uint64_t size) {
        all = size;
        if (size <= format.size()) throw std::runtime_error(wanted.wrong);
        if (const auto present = fs::file_size(to, error); !error && present == size && (wanted.sha256.empty() ? !wanted.renew : sha256(to, cancel) == wanted.sha256)) return false;
        const auto space = fs::space(folder, error);
        if (!error && space.available < size)
            throw std::runtime_error(tr("Nella cartella di installazione servono ", "The installation folder needs ") + std::to_string(size / 1000000 + 1) + tr(" MB liberi, ce ne sono ", " MB free, there are ") +
                                     std::to_string(space.available / 1000000));
        file = std::make_unique<NewFile>(to);
        return true;
    };
    const auto write = [&](const char* data, std::size_t size) {
        if (start.size() < format.size()) {
            start.append(data, std::min(size, format.size() - start.size()));
            if (start != format.substr(0, start.size())) throw std::runtime_error(wanted.wrong);
        }
        file->write(data, size);
        sum.add(data, size);
        report(done += size, all);
    };
    bool complete = false;
    try {
        complete = get(wanted.link, begin, write, cancel);
    } catch (const Missing&) {
        throw std::runtime_error(tr("Il file non è più a questo indirizzo. Scaricalo dalla pagina delle release e usa \"Scegli file\".", "The file is no longer at this address. Get it from the page of the releases and use \"Choose file\"."));
    }
    if (!complete) return; // it was there
    if (done != all || (!wanted.sha256.empty() && sum.finish() != wanted.sha256)) throw std::runtime_error(wanted.wrong);
    file->finish();
}
}

void download::backgrounds(Edition edition, const fs::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report,
                           const std::atomic<bool>& cancel, bool renew) {
    std::string from = link(edition), sum;
    if (*F1_RELEASES_URL) {
        try {
            const auto list = whole(F1_RELEASES_URL "?per_page=30", 16u << 20, [](std::uint64_t, std::uint64_t) {}, cancel);
            if (const auto found = release::with_file({list.begin(), list.end()}, F1_NUMBER, edition == Edition::italian ? "f1-hd.dat" : "f1-hd-english.dat")) from = found->url, sum = found->sha256;
        } catch (const tools::Cancelled&) {
            throw;
        } catch (const std::exception&) {
            // The link is still there.
        }
    }
    fetch({from, "F1MHD002", install::backgrounds_name, tr("Questo launcher è stato compilato senza il link alla grafica HD.", "This launcher was compiled without a link to the HD graphics."),
           tr("Il file scaricato non è completo o non è la grafica HD di questo launcher.", "The downloaded file is incomplete or not the HD graphics of this launcher."), sum, renew}, folder, report, cancel);
}

void download::films(const fs::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel) {
    fetch({films_link(), "F1FILM01", install::films_name, tr("Questo launcher è stato compilato senza il link ai filmati HD.", "This launcher was compiled without a link to the HD films."),
           tr("Il file scaricato non è completo o non contiene i filmati HD di questo launcher.", "The downloaded file is incomplete or not the HD films of this launcher.")}, folder, report, cancel);
}
