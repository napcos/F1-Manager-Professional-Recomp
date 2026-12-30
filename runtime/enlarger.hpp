#pragma once
#include "enlarging.hpp"
#include "rays.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// NVIDIA DLSS or AMD FSR for the 3D view: the graphics card draws the view
// with fewer pixels, each time a part of a pixel off its place, and a neural
// network makes the large picture out of the last ones. For that it has to know
// how far away everything is and how it has moved, which rays find out (see
// Rays), so only cards with ray tracing can do this, also while the effects of
// ray tracing are off. Both come from their makers; the launcher installs them
// for players who want them, see launcher/upscalers.hpp.
class Enlarger {
public:
    using Kind = enlarging::Kind;
    using State = enlarging::State;
    using Found = enlarging::Found;
    // Which one is for the graphics card, if any: DLSS for NVIDIA's, when it is
    // there, and else FSR, whose older kind runs on any card. "folder" has one
    // of its own for each. "slow" also takes a card that is a program, for tests.
    static Found look(const VkPhysicalDeviceProperties& card, bool can_trace, const std::filesystem::path& folder, bool slow);

    static float ratio(int mode); // how many times larger the picture gets, across and down

    // What it needs of Vulkan. Asked before the instance and before the device is made.
    static std::vector<std::string> instance_extensions(const std::filesystem::path& folder);
    struct Extras {
        std::vector<std::string> extensions;
        VkPhysicalDeviceFeatures basic{};
        VkPhysicalDeviceVulkan11Features eleven{};
        VkPhysicalDeviceVulkan13Features thirteen{};
        VkPhysicalDeviceComputeShaderDerivativesFeaturesNV derivatives{}; // the same as KHR's
        VkPhysicalDeviceCoherentMemoryFeaturesAMD coherent{};
        VkPhysicalDeviceCooperativeMatrixFeaturesKHR matrix{};
        struct Float8 { // VkPhysicalDeviceShaderFloat8FeaturesEXT, which is newer than our headers
            VkStructureType type;
            void* next;
            VkBool32 numbers, matrices;
        } float8{};
    };
    // Adds to the features that rays need; "wanted" and "rays" must stay there.
    static void ask(Extras& wanted, Rays::Features& rays, const Rays::Card& card, Kind kind, const std::filesystem::path& folder);

    // Throws std::runtime_error when it cannot be used.
    static std::unique_ptr<Enlarger> open(Kind kind, const Rays::Card& card, VkDevice device, PFN_vkGetDeviceProcAddr get, const std::filesystem::path& folder);
    virtual ~Enlarger() = default; // the graphics card must not draw any more
    virtual std::string name() const = 0; // for the player

    struct Size {
        int width = 0, height = 0, to_width = 0, to_height = 0, mode = 0;
        bool operator==(const Size& o) const { return width == o.width && height == o.height && to_width == o.to_width && to_height == o.to_height && mode == o.mode; }
    };
    virtual void prepare(const Size& size) = 0; // while the graphics card does not draw
    struct Step {
        Rays::Picture colours, distances, motion; // for shaders to read
        Rays::Picture result;                     // for shaders to write
        float right = 0, down = 0;                // see Rays::Moves
        float milliseconds = 16;                  // since the last one
        float height_seen = 1;                    // the angle of the view, up and down
        bool cut = false;                         // nothing of the last picture is in this one
    };
    virtual void record(VkCommandBuffer buffer, const Step& step) = 0;

protected:
    Enlarger() = default;
};

// Of enlarger_dlss.cpp, which is only built with F1_DLSS.
namespace dlss {
std::vector<std::string> instance_extensions(const std::filesystem::path& folder);
std::vector<std::string> device_extensions(const Rays::Card& card, const std::filesystem::path& folder);
std::unique_ptr<Enlarger> open(const Rays::Card& card, VkDevice device, PFN_vkGetDeviceProcAddr get, const std::filesystem::path& folder);
}
