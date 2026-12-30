#include "enlarger.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <stdexcept>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <ffx_upscale.h>
#include <vk/ffx_api_vk.h>
#endif

namespace fs = std::filesystem;
namespace {
constexpr std::uint32_t nvidia = 0x10de;
#ifndef _WIN32
constexpr std::uint32_t amd = 0x1002;
#endif

[[maybe_unused]] fs::path folder_of(const fs::path& folder, Enlarger::Kind kind) { return folder / (kind == Enlarger::Kind::dlss ? "dlss" : "fsr4"); }

#ifdef _WIN32
constexpr const char* loader_name = "amd_fidelityfx_loader_vk.dll";
constexpr const char* network_name = "amd_fidelityfx_upscaler_vk.dll";
#endif

[[maybe_unused]] bool installed(const fs::path& folder, Enlarger::Kind kind) {
    std::error_code error;
#ifdef _WIN32
    if (kind == Enlarger::Kind::fsr) return fs::exists(folder / loader_name, error) && fs::exists(folder / network_name, error);
    return fs::exists(folder / "nvngx_dlss.dll", error);
#else
    if (kind == Enlarger::Kind::fsr) return false;
    for (const auto& file : fs::directory_iterator(folder, error))
        if (file.path().filename().string().rfind("libnvidia-ngx-dlss.so.", 0) == 0) return true;
    return false;
#endif
}

#ifdef _WIN32
// FSR of AMD's FidelityFX SDK. The library chooses the network for the card by itself.
class Fsr final : public Enlarger {
public:
    Fsr(const Rays::Card& card, VkDevice device, PFN_vkGetDeviceProcAddr get, const fs::path& folder) : device_{device, card.card, get} {
        library_ = LoadLibraryExW((folder / loader_name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); // it looks for the other one beside itself
        if (!library_) throw std::runtime_error("FSR does not start (" + std::to_string(GetLastError()) + ")");
        try {
            const auto find = [&](auto& function, const char* name) {
                function = reinterpret_cast<std::decay_t<decltype(function)>>(reinterpret_cast<void*>(GetProcAddress(library_, name)));
                if (!function) throw std::runtime_error(std::string("FSR has no ") + name);
            };
            find(create_, "ffxCreateContext");
            find(destroy_, "ffxDestroyContext");
            find(query_, "ffxQuery");
            find(dispatch_, "ffxDispatch");
            choose_version();
        } catch (...) {
            FreeLibrary(library_);
            throw;
        }
    }
    ~Fsr() override {
        close();
        FreeLibrary(library_);
    }
    std::string name() const override { return name_; }

    void prepare(const Size& size) override {
        if (context_ && size == size_) return;
        close();
        ffxCreateContextDescUpscaleVersion version{};
        version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
        version.version = FFX_UPSCALER_VERSION;
        ffxOverrideVersion chosen{};
        chosen.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
        chosen.header.pNext = &version.header;
        chosen.versionId = version_;
        ffxCreateBackendVKDesc card{};
        card.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        card.header.pNext = &chosen.header;
        card.deviceContext = device_;
        ffxCreateContextDescUpscale wanted{};
        wanted.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        wanted.header.pNext = &card.header;
        wanted.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_DEPTH_INFINITE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE | FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
        wanted.fpMessage = [](std::uint32_t, const wchar_t* text) { std::fprintf(stderr, "FSR: %ls\n", text); };
        wanted.maxRenderSize = {static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height)};
        wanted.maxUpscaleSize = {static_cast<std::uint32_t>(size.to_width), static_cast<std::uint32_t>(size.to_height)};
        check(create_(&context_, &wanted.header, nullptr), "ffxCreateContext");
        size_ = size;
        cut_ = true;
    }

    void record(VkCommandBuffer buffer, const Step& step) override {
        ffxDispatchDescUpscale work{};
        work.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        work.commandList = buffer;
        work.color = picture(step.colours, size_.width, size_.height, false);
        work.depth = picture(step.distances, size_.width, size_.height, false);
        work.motionVectors = picture(step.motion, size_.width, size_.height, false);
        work.output = picture(step.result, size_.to_width, size_.to_height, true);
        work.jitterOffset = {step.right, step.down};
        work.motionVectorScale = {1, 1};
        work.renderSize = {static_cast<std::uint32_t>(size_.width), static_cast<std::uint32_t>(size_.height)};
        work.upscaleSize = {static_cast<std::uint32_t>(size_.to_width), static_cast<std::uint32_t>(size_.to_height)};
        work.frameTimeDelta = step.milliseconds;
        work.preExposure = 1;
        work.reset = step.cut || cut_;
        // With the distance the other way round these two change places.
        work.cameraNear = 3.402823466e+38f, work.cameraFar = 0.05f;
        work.cameraFovAngleVertical = step.height_seen;
        work.viewSpaceToMetersFactor = 1;
        work.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
        check(dispatch_(&context_, &work.header), "ffxDispatch");
        cut_ = false;
    }

private:
    static void check(ffxReturnCode_t result, const char* what) {
        if (result != FFX_API_RETURN_OK) throw std::runtime_error(std::string(what) + " failed (" + std::to_string(result) + ")");
    }

    // The newest. The network of FSR 4 is only there for AMD's cards; the others get FSR 3.1.
    void choose_version() {
        std::uint64_t count = 0;
        ffxQueryDescGetVersions ask{};
        ask.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
        ask.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        ask.device = &device_;
        ask.outputCount = &count;
        check(query_(nullptr, &ask.header), "ffxQuery");
        std::vector<std::uint64_t> numbers(count);
        std::vector<const char*> names(count);
        ask.versionIds = numbers.data(), ask.versionNames = names.data();
        check(query_(nullptr, &ask.header), "ffxQuery");
        const char* chosen = nullptr;
        for (std::size_t i = 0; i < std::min<std::size_t>(count, names.size()); ++i) {
            if (!names[i]) continue;
            if (chosen && std::strcmp(names[i], chosen) <= 0) continue;
            chosen = names[i], version_ = numbers[i];
        }
        if (!chosen) throw std::runtime_error("no FSR for this graphics card");
        const std::string whole = chosen;
        name_ = "FSR " + (whole[0] == '4' ? "4" : whole.substr(0, whole.find('.', whole.find('.') + 1)));
        std::fprintf(stderr, "Enlarging the 3D view with FSR %s\n", chosen);
    }

    static FfxApiResource picture(const Rays::Picture& from, int width, int height, bool written) {
        VkImageCreateInfo about{};
        about.imageType = VK_IMAGE_TYPE_2D;
        about.format = from.format;
        about.extent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        about.mipLevels = about.arrayLayers = 1;
        about.usage = VK_IMAGE_USAGE_SAMPLED_BIT | (written ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        return ffxApiGetResourceVK(reinterpret_cast<void*>(from.image), ffxApiGetImageResourceDescriptionVK(from.image, about, 0),
                                   written ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_COMPUTE_READ);
    }

    void close() {
        if (context_) destroy_(&context_, nullptr);
        context_ = nullptr;
    }

    VkDeviceContext device_;
    HMODULE library_ = nullptr;
    PfnFfxCreateContext create_ = nullptr;
    PfnFfxDestroyContext destroy_ = nullptr;
    PfnFfxQuery query_ = nullptr;
    PfnFfxDispatch dispatch_ = nullptr;
    std::uint64_t version_ = 0;
    std::string name_;
    ffxContext context_ = nullptr;
    Size size_;
    bool cut_ = true;
};
#endif
}

Enlarger::Found Enlarger::look(const VkPhysicalDeviceProperties& card, bool can_trace, const fs::path& folder, bool slow) {
    Found found;
    if (!can_trace || folder.empty()) return found;
    if (card.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU && !slow) return found;
    if (card.vendorID == nvidia) {
#ifdef F1_DLSS
        found = {Kind::dlss, installed(folder_of(folder, Kind::dlss), Kind::dlss) ? State::ready : State::not_installed};
        if (found.state == State::ready) return found;
#else
        found = {Kind::dlss, State::not_built};
#endif
    }
#ifdef _WIN32
    if (installed(folder_of(folder, Kind::fsr), Kind::fsr)) return {Kind::fsr, State::ready, {}, {}, found.state};
    if (card.vendorID != nvidia) return {Kind::fsr, State::not_installed};
#else
    if (card.vendorID == amd) return {Kind::fsr, State::other_system};
#endif
    return found;
}

float Enlarger::ratio(int mode) {
    constexpr float ratios[enlarging::modes] = {1.5f, 1.7f, 2, 3, 1};
    return ratios[std::clamp(mode, 0, enlarging::modes - 1)];
}

std::vector<std::string> Enlarger::instance_extensions([[maybe_unused]] const fs::path& folder) {
#ifdef F1_DLSS
    if (const auto own = folder_of(folder, Kind::dlss); !folder.empty() && installed(own, Kind::dlss)) return dlss::instance_extensions(own);
#endif
    return {};
}

void Enlarger::ask(Extras& wanted, Rays::Features& rays, const Rays::Card& card, Kind kind, [[maybe_unused]] const fs::path& folder) {
    const auto names = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(card.get(card.instance, "vkEnumerateDeviceExtensionProperties"));
    const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(card.get(card.instance, "vkGetPhysicalDeviceProperties"));
    const auto features = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(card.get(card.instance, "vkGetPhysicalDeviceFeatures2"));
    std::uint32_t count = 0;
    names(card.card, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> all(count);
    names(card.card, nullptr, &count, all.data());
    const auto has = [&](const std::string& name) { return std::any_of(all.begin(), all.end(), [&](const auto& e) { return name == e.extensionName; }); };
#ifdef F1_DLSS
    if (kind == Kind::dlss) {
        for (auto& name : dlss::device_extensions(card, folder_of(folder, kind)))
            // Rays switch on the newer kind of this one, and both together are not allowed.
            if (has(name) && name != VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME) wanted.extensions.push_back(std::move(name));
        return;
    }
#endif
    if (kind != Kind::fsr) return;
    // FSR looks at what the card can do, not at what was switched on, so all of that has to be.
    VkPhysicalDeviceProperties about;
    properties(card.card, &about);
    VkPhysicalDeviceVulkan12Features twelve{};
    twelve.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    void** next = &twelve.pNext;
    const auto add = [&](auto& part, VkStructureType type, void** its_next) {
        std::memcpy(&part, &type, sizeof type);
        *next = &part;
        next = its_next;
    };
    const auto add_extension = [&](const char* name, auto& part, VkStructureType type, void** its_next) {
        if (!has(name)) return;
        wanted.extensions.emplace_back(name);
        add(part, type, its_next);
    };
    add(wanted.eleven, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &wanted.eleven.pNext);
    if (about.apiVersion >= VK_API_VERSION_1_3) add(wanted.thirteen, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &wanted.thirteen.pNext);
    add_extension("VK_KHR_compute_shader_derivatives", wanted.derivatives, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV, &wanted.derivatives.pNext);
    add_extension(VK_AMD_DEVICE_COHERENT_MEMORY_EXTENSION_NAME, wanted.coherent, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COHERENT_MEMORY_FEATURES_AMD, &wanted.coherent.pNext);
    add_extension(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME, wanted.matrix, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR, &wanted.matrix.pNext);
    add_extension("VK_EXT_shader_float8", wanted.float8, static_cast<VkStructureType>(1000567000), &wanted.float8.next);
    // It asks for the function under its old name.
    if (has(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME)) wanted.extensions.emplace_back(VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME);
    VkPhysicalDeviceFeatures2 can{};
    can.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    can.pNext = &twelve;
    features(card.card, &can);
    wanted.basic = can.features;
    wanted.basic.robustBufferAccess = VK_FALSE; // slower, and of no use here
    wanted.eleven.protectedMemory = VK_FALSE;
    wanted.thirteen.robustImageAccess = VK_FALSE;
    twelve.bufferDeviceAddressCaptureReplay = twelve.bufferDeviceAddressMultiDevice = VK_FALSE;
    // One structure for what rays need and the rest; it has all that rays need, see Rays::possible.
    auto* const others = rays.more.pNext;
    rays.more = twelve;
    *next = others;
}

std::unique_ptr<Enlarger> Enlarger::open(Kind kind, [[maybe_unused]] const Rays::Card& card, [[maybe_unused]] VkDevice device, [[maybe_unused]] PFN_vkGetDeviceProcAddr get,
                                         [[maybe_unused]] const fs::path& folder) {
#ifdef F1_DLSS
    if (kind == Kind::dlss) return dlss::open(card, device, get, folder_of(folder, kind));
#endif
#ifdef _WIN32
    if (kind == Kind::fsr) return std::make_unique<Fsr>(card, device, get, folder_of(folder, kind));
#endif
    throw std::runtime_error(kind == Kind::dlss ? "this program was built without DLSS" : "there is no FSR for this system");
}
