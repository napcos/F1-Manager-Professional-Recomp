// DLSS through NVIDIA's NGX. Only built with -DF1_DLSS=ON, because it needs
// files of NVIDIA that are not part of this program; see the README and the
// exception in LICENSE-EXCEPTION.md.
#include "enlarger.hpp"

#define VK_NO_PROTOTYPES
#include <nvsdk_ngx_helpers_vk.h>

#include <cstdio>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
constexpr const char* project = "5b0f6a3e-7d52-4c1f-9a86-2e4c1f3d70b9"; // of this program, made up for it
constexpr const char* engine_version = "1.0";

// Where NGX finds the network, and where it may write its logs.
struct Places {
    std::wstring folder;
    const wchar_t* list[1];
    NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_FeatureDiscoveryInfo about{};
    explicit Places(const fs::path& where) : folder(where.wstring()), list{folder.c_str()} {
        common.PathListInfo.Path = list;
        common.PathListInfo.Length = 1;
        common.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF;
        about.SDKVersion = NVSDK_NGX_Version_API;
        about.FeatureID = NVSDK_NGX_Feature_SuperSampling;
        about.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
        about.Identifier.v.ProjectDesc = {project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, engine_version};
        about.ApplicationDataPath = folder.c_str();
        about.FeatureInfo = &common;
    }
    Places(const Places&) = delete;
};

std::string number(NVSDK_NGX_Result result) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(result));
    return text;
}
void check(NVSDK_NGX_Result result, const char* what) {
    if (NVSDK_NGX_FAILED(result)) throw std::runtime_error(std::string(what) + " failed (" + number(result) + ")");
}

std::vector<std::string> names(NVSDK_NGX_Result result, std::uint32_t count, const VkExtensionProperties* all) {
    std::vector<std::string> found;
    if (NVSDK_NGX_SUCCEED(result) && all)
        for (std::uint32_t i = 0; i < count; ++i) found.emplace_back(all[i].extensionName);
    return found;
}

class Dlss final : public Enlarger {
public:
    Dlss(const Rays::Card& card, VkDevice device, PFN_vkGetDeviceProcAddr get, const fs::path& folder) : places_(folder), device_(device) {
        check(NVSDK_NGX_VULKAN_Init_with_ProjectID(project, NVSDK_NGX_ENGINE_TYPE_CUSTOM, engine_version, places_.folder.c_str(), card.instance, card.card, device, card.get, get,
                                                   &places_.common), "Starting DLSS");
        try {
            check(NVSDK_NGX_VULKAN_GetCapabilityParameters(&settings_), "Asking for DLSS");
            int can = 0;
            if (NVSDK_NGX_FAILED(NVSDK_NGX_Parameter_GetI(settings_, NVSDK_NGX_Parameter_SuperSampling_Available, &can)) || !can) {
                int why = 0, old_driver = 0;
                NVSDK_NGX_Parameter_GetI(settings_, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &why);
                NVSDK_NGX_Parameter_GetI(settings_, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &old_driver);
                throw std::runtime_error(old_driver ? "DLSS needs a newer driver of the graphics card" : "DLSS is not available (" + number(static_cast<NVSDK_NGX_Result>(why)) + ")");
            }
        } catch (...) {
            close();
            throw;
        }
        std::fprintf(stderr, "Enlarging the 3D view with NVIDIA DLSS\n");
    }
    ~Dlss() override { close(); }
    std::string name() const override { return "DLSS 4.5"; }

    void prepare(const Size& size) override {
        if (size == size_) return;
        release();
        size_ = size;
    }

    void record(VkCommandBuffer buffer, const Step& step) override {
        const bool first = !network_;
        if (first) {
            constexpr NVSDK_NGX_PerfQuality_Value qualities[enlarging::modes] = {NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_Balanced, NVSDK_NGX_PerfQuality_Value_MaxPerf,
                                                                      NVSDK_NGX_PerfQuality_Value_UltraPerformance, NVSDK_NGX_PerfQuality_Value_DLAA};
            NVSDK_NGX_DLSS_Create_Params wanted{};
            wanted.Feature.InWidth = static_cast<unsigned>(size_.width), wanted.Feature.InHeight = static_cast<unsigned>(size_.height);
            wanted.Feature.InTargetWidth = static_cast<unsigned>(size_.to_width), wanted.Feature.InTargetHeight = static_cast<unsigned>(size_.to_height);
            wanted.Feature.InPerfQualityValue = qualities[size_.mode];
            wanted.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
            check(NGX_VULKAN_CREATE_DLSS_EXT1(device_, buffer, 1, 1, &network_, settings_, &wanted), "Preparing DLSS");
        }
        auto colours = picture(step.colours, size_.width, size_.height, false), distances = picture(step.distances, size_.width, size_.height, false),
             motion = picture(step.motion, size_.width, size_.height, false), result = picture(step.result, size_.to_width, size_.to_height, true);
        NVSDK_NGX_VK_DLSS_Eval_Params work{};
        work.Feature.pInColor = &colours;
        work.Feature.pInOutput = &result;
        work.pInDepth = &distances;
        work.pInMotionVectors = &motion;
        work.InJitterOffsetX = step.right, work.InJitterOffsetY = step.down;
        work.InRenderSubrectDimensions = {static_cast<unsigned>(size_.width), static_cast<unsigned>(size_.height)};
        work.InReset = step.cut || first;
        work.InMVScaleX = work.InMVScaleY = 1;
        work.InFrameTimeDeltaInMsec = step.milliseconds;
        check(NGX_VULKAN_EVALUATE_DLSS_EXT(buffer, network_, settings_, &work), "DLSS");
    }

private:
    static NVSDK_NGX_Resource_VK picture(const Rays::Picture& from, int width, int height, bool written) {
        return NVSDK_NGX_Create_ImageView_Resource_VK(from.view, from.image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}, from.format, static_cast<unsigned>(width),
                                                      static_cast<unsigned>(height), written);
    }
    void release() {
        if (network_) NVSDK_NGX_VULKAN_ReleaseFeature(network_);
        network_ = nullptr;
    }
    void close() {
        release();
        if (settings_) NVSDK_NGX_VULKAN_DestroyParameters(settings_);
        settings_ = nullptr;
        NVSDK_NGX_VULKAN_Shutdown1(device_);
    }

    Places places_;
    VkDevice device_;
    NVSDK_NGX_Parameter* settings_ = nullptr;
    NVSDK_NGX_Handle* network_ = nullptr;
    Size size_;
};
}

std::vector<std::string> dlss::instance_extensions(const fs::path& folder) {
    const Places places(folder);
    std::uint32_t count = 0;
    VkExtensionProperties* all = nullptr;
    const auto result = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&places.about, &count, &all);
    return names(result, count, all);
}
std::vector<std::string> dlss::device_extensions(const Rays::Card& card, const fs::path& folder) {
    const Places places(folder);
    std::uint32_t count = 0;
    VkExtensionProperties* all = nullptr;
    const auto result = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(card.instance, card.card, &places.about, &count, &all);
    return names(result, count, all);
}
std::unique_ptr<Enlarger> dlss::open(const Rays::Card& card, VkDevice device, PFN_vkGetDeviceProcAddr get, const fs::path& folder) {
    return std::make_unique<Dlss>(card, device, get, folder);
}
