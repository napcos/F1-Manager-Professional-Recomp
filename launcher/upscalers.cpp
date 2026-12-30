#include "upscalers.hpp"

#include "download.hpp"
#include "new_file.hpp"
#include "recomp/language.hpp"
#include "recomp/le.hpp"

#include <stdexcept>

namespace fs = std::filesystem;
using recomp::tr;

// Fixed versions, at addresses whose content does not change.
#define NVIDIA_FILES "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/"
#define AMD_FILES "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/"

const std::vector<upscalers::Upscaler>& upscalers::all() {
    static const std::vector<Upscaler> list{
        {"dlss", "DLSS 4.5", "NVIDIA", "Per schede NVIDIA GeForce RTX", "For NVIDIA GeForce RTX cards",
         {
#ifdef _WIN32
             {"nvngx_dlss.dll", NVIDIA_FILES "lib/Windows_x86_64/rel/nvngx_dlss.dll", 58956912, "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e"},
#else
             {"libnvidia-ngx-dlss.so.310.9.16", NVIDIA_FILES "lib/Linux_x86_64/rel/libnvidia-ngx-dlss.so.310.9.16", 59481944, "30982c937afed85c96b8d313323de9a650a2eec6de1bb0f714b21750f4ce98f6"},
#endif
             {"LICENSE.txt", NVIDIA_FILES "LICENSE.txt", 26620, "d4216e39ebef5f9b50a6712ebb37beeb5379862a67733a9999c651f21592aaf0"},
         }},
#ifdef _WIN32 // AMD has no files for Linux
        {"fsr4", "FSR 4", "AMD", "Per schede AMD: FP8 su RX 9000, INT8 su RX 7000 e 6000. Sulle altre usa FSR 3.1", "For AMD cards: FP8 on RX 9000, INT8 on RX 7000 and 6000. Others get FSR 3.1",
         {
             {"amd_fidelityfx_loader_vk.dll", AMD_FILES "Kits/FidelityFX/signedbin/amd_fidelityfx_loader_vk.dll", 39184, "38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9"},
             {"amd_fidelityfx_upscaler_vk.dll", AMD_FILES "Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_vk.dll", 36135696, "4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7"},
             {"license.md", AMD_FILES "docs/license.md", 65681, "410f9c138e766e846acf2dc93db768198def0293a017d7e3296815b451688dbe"},
         }},
#endif
    };
    return list;
}

std::uint64_t upscalers::Upscaler::size() const {
    std::uint64_t sum = 0;
    for (const auto& file : files) sum += file.size;
    return sum;
}

fs::path upscalers::folder(const Upscaler& upscaler, const fs::path& game) { return game / "upscaling" / upscaler.id; }

bool upscalers::installed(const Upscaler& upscaler, const fs::path& game) {
    for (const auto& file : upscaler.files) {
        std::error_code error;
        if (const auto size = fs::file_size(folder(upscaler, game) / file.name, error); error || size != file.size) return false;
    }
    return true;
}

void upscalers::install(const Upscaler& upscaler, const fs::path& game, const std::function<void(std::uint64_t, std::uint64_t)>& report,
                        const std::atomic<bool>& cancel) {
    const auto to = folder(upscaler, game);
    const auto all = upscaler.size();
    report(0, 0);
    std::error_code error;
    fs::create_directories(to, error);
    if (!fs::is_directory(to, error)) throw std::runtime_error(tr("Non riesco a creare la cartella ", "Cannot create the folder ") + to.u8string());
    try {
        std::uint64_t before = 0;
        for (const auto& file : upscaler.files) {
            const auto wrong = [&] {
                return std::runtime_error(std::string(file.name) + tr(": il file scaricato non è quello previsto, quindi non l'ho installato.", ": the downloaded file is not the expected one, so it was not installed."));
            };
            recomp::Bytes content;
            content.reserve(file.size);
            download::file(file.url, [&](const char* data, std::size_t size) {
                if (content.size() + size > file.size) throw wrong();
                content.insert(content.end(), data, data + size);
                report(before + content.size(), all);
            }, cancel);
            if (content.size() != file.size || recomp::sha256(content) != file.hash) throw wrong();
            NewFile out(to / file.name);
            out.write(content.data(), content.size());
            out.finish();
            before += file.size;
        }
    } catch (...) {
        remove(upscaler, game);
        throw;
    }
}

void upscalers::remove(const Upscaler& upscaler, const fs::path& game) {
    const auto from = folder(upscaler, game);
    std::error_code error;
    // Only what is ours, and folders only when they are empty.
    for (const auto& file : upscaler.files) fs::remove(from / file.name, error);
    fs::remove(from, error);
    fs::remove(from.parent_path(), error);
}
