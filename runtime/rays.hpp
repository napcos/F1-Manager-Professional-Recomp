#pragma once
#include "world.hpp"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

// Ray tracing for the 3D view of the track, on graphics cards that are made
// for it. The card draws the view as always (see Gpu); from each of its pixels
// rays then go through the whole circuit, see World: to the sun, for shadows;
// a short way in all directions, for the darkness in corners and under cars;
// and mirrored, for reflections on cars, windows, water and wet roads.
class Rays {
public:
    struct Card {
        VkInstance instance;
        VkPhysicalDevice card;
        PFN_vkGetInstanceProcAddr get;
    };
    // Whether the graphics card can do this with hardware of its own, so that it is fast.
    static bool possible(const Card& card);
    // What vkCreateDevice needs for it: names of extensions, and a chain of features.
    static const std::vector<const char*>& extensions();
    struct Features {
        VkPhysicalDeviceVulkan12Features more{};
        VkPhysicalDeviceAccelerationStructureFeaturesKHR shapes{};
        VkPhysicalDeviceRayQueryFeaturesKHR queries{};
    };
    static void* features(Features& wanted); // for pNext; "wanted" must stay there

    static constexpr std::size_t frames = 2; // in work at the same time
    static constexpr std::uint32_t most_images = 1024;
    // Throws std::runtime_error when something is missing.
    Rays(const Card& card, VkDevice device, VkQueue queue, std::uint32_t family, PFN_vkGetDeviceProcAddr get, VkPipelineCache shaders);
    ~Rays(); // the graphics card must not draw any more
    Rays(const Rays&) = delete;

    struct Options {
        bool lights = true, mirrors = true;
        int quality = 1; // 0 to 2
        bool operator==(const Options& o) const { return lights == o.lights && mirrors == o.mirrors && quality == o.quality; }
    };
    // For an enlarger, see enlarger.hpp: the view is drawn a part of a pixel off
    // its place, and the rays also find out what has moved since the last time.
    struct Moves {
        bool wanted = false;
        float right = 0, down = 0; // that part
    };
    struct Image { // a texture on the graphics card
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        std::array<float, 3> light{1, 1, 1};
    };
    struct View {
        std::shared_ptr<const World> world;
        std::vector<Image> images;               // the first one is of the sky, if there is any
        std::vector<int> image_of;               // for each material of the world, or -1
        std::vector<std::array<float, 3>> plain; // the colours of those without
        bool sky = false;
        float sky_x = 0, sky_y = 0;              // which place of the sky, 0 to 1, is in the middle of the view
        float sky_width = 1, sky_height = 1;     // how much of the sky the view shows
        bool sky_seen = false;                   // whether those are known for this view
        std::array<float, 3> below_sky{}, sky_light{};
        float aspect = 1;                        // of the view
    };
    // Between frames: loads the shapes of a new circuit and makes room for the
    // view. "drawn" is the picture that the rays make better.
    void prepare(const View& view, VkImageView drawn, int width, int height);
    // Into the commands of a frame that the graphics card does not use any
    // more, after the view was drawn.
    void record(VkCommandBuffer buffer, std::size_t frame, const View& view, const Options& options, const Moves& moves);
    struct Picture {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
    };
    // The results, for shaders to read. The last two only when "moves" are
    // wanted: 0.05 m by the distance, and pixels to where each pixel was before.
    Picture finished() const, distances() const, motion() const;
    bool cut() const; // whether the last view had nothing to do with the one before

private:
    struct Work;
    std::unique_ptr<Work> work_;
};
