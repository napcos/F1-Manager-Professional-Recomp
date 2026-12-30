#include "gpu.hpp"
#include "enlarger.hpp"
#include "rays.hpp"
#include "scene_art.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace {
#include "shaders/spirv.inc"

#define INSTANCE_FUNCTIONS(each)                                                                                                       \
    each(DestroyInstance) each(EnumeratePhysicalDevices) each(GetPhysicalDeviceProperties) each(GetPhysicalDeviceMemoryProperties)     \
    each(GetPhysicalDeviceFeatures)                                                                                                    \
    each(GetPhysicalDeviceQueueFamilyProperties) each(EnumerateDeviceExtensionProperties) each(CreateDevice) each(GetDeviceProcAddr)   \
    each(DestroySurfaceKHR) each(GetPhysicalDeviceSurfaceSupportKHR) each(GetPhysicalDeviceSurfaceCapabilitiesKHR)                     \
    each(GetPhysicalDeviceSurfaceFormatsKHR) each(GetPhysicalDeviceSurfacePresentModesKHR)
#define DEVICE_FUNCTIONS(each)                                                                                                         \
    each(DestroyDevice) each(GetDeviceQueue) each(DeviceWaitIdle) each(CreateSwapchainKHR) each(DestroySwapchainKHR)                   \
    each(GetSwapchainImagesKHR) each(AcquireNextImageKHR) each(QueuePresentKHR) each(QueueSubmit) each(CreateImage) each(DestroyImage) \
    each(CreateImageView) each(DestroyImageView) each(GetImageMemoryRequirements) each(GetBufferMemoryRequirements)                    \
    each(AllocateMemory) each(FreeMemory) each(BindImageMemory) each(BindBufferMemory) each(MapMemory) each(CreateBuffer)              \
    each(DestroyBuffer) each(CreateSampler) each(DestroySampler) each(CreateShaderModule) each(DestroyShaderModule)                    \
    each(CreateRenderPass) each(DestroyRenderPass) each(CreateFramebuffer) each(DestroyFramebuffer)                                    \
    each(CreateDescriptorSetLayout) each(DestroyDescriptorSetLayout) each(CreateDescriptorPool) each(DestroyDescriptorPool)            \
    each(AllocateDescriptorSets) each(UpdateDescriptorSets) each(CreatePipelineLayout) each(DestroyPipelineLayout)                     \
    each(CreatePipelineCache) each(DestroyPipelineCache) each(GetPipelineCacheData) each(CreateGraphicsPipelines) each(DestroyPipeline) each(CreateCommandPool) each(DestroyCommandPool) each(AllocateCommandBuffers)  \
    each(BeginCommandBuffer) each(EndCommandBuffer) each(CmdPipelineBarrier) each(CmdCopyBufferToImage) each(CmdBeginRenderPass)       \
    each(CmdEndRenderPass) each(CmdBindPipeline) each(CmdBindDescriptorSets) each(CmdPushConstants) each(CmdSetViewport)               \
    each(CmdSetScissor) each(CmdDraw) each(CmdBindVertexBuffers) each(FreeDescriptorSets) each(CreateFence) each(DestroyFence) each(WaitForFences) each(ResetFences)                       \
    each(CreateSemaphore) each(DestroySemaphore)

void check(VkResult result, const char* what) {
    if (result < 0) throw std::runtime_error(std::string(what) + " failed (" + std::to_string(result) + ")");
}

// The same as in finish.frag.
struct Settings {
    std::int32_t picture[4], panel[4], film_box[4], icon_boxes[Scenery::icon_count][4];
    float light, brightness;
    std::int32_t filter, shows, lit, wing, wing_units, sprites;
    float team[256][4];
    std::int32_t view[4], spread[4], pointer[4], pointer_by[4], bar[4];
};
enum Shows { scenery_shows = 1, front_shows = 2, film_shows = 4, icons_show = 8, behind_team = 16, front_team = 32, film_team = 64 };

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer target = VK_NULL_HANDLE; // of those that shaders draw
    VkFormat format = VK_FORMAT_UNDEFINED;
    int width = 0, height = 0;
    std::uint32_t sizes = 1;
};
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint8_t* bytes = nullptr;
    VkDeviceSize size = 0;
};

enum Binding { settings_at, source_at, in_front_at, smooth_at, edges_at, large_at, art_at, team_at, icons_at, panel_at, sprites_at, scene_at, scene_shows_at, bar_at, binding_count };
constexpr VkFormat depth_format = VK_FORMAT_D32_SFLOAT, view_format = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkSampleCountFlagBits view_samples = VK_SAMPLE_COUNT_4_BIT; // which every graphics card has
constexpr std::uint32_t arts = 3; // behind, in front, film
constexpr std::uint32_t textures_in_set = binding_count - 1 + 2 * (arts - 1);
}

struct Gpu::Work {
    // What the game's thread hands over.
    struct Picture {
        std::vector<std::uint8_t> pixels, numbers, palette;
        int width = 0, height = 0;
        Scenery::Pointer pointer;
        std::shared_ptr<const std::vector<DrawnSprite>> drawn;
        ShownScene scene;
    };
    struct Panel {
        std::vector<std::uint32_t> pixels;
        int width = 0, height = 0;
    };
    std::mutex mutex;
    std::condition_variable changed, ended;
    Picture waiting;
    Panel waiting_panel, waiting_bar;
    int waiting_bar_left = 0, waiting_bar_top = 0;
    Layout waiting_layout;
    bool has_picture = false, has_panel = false, has_bar = false, repaint = false, stopping = false, has_ended = false;
    std::atomic<bool> failed{false};

    Picture last; // of the game's thread
    float track_same = 0; // the same; 0 without a view in its last picture

    // All others belong to the thread that draws, once it runs.
    std::shared_ptr<Scenery> scenery;
    std::unique_ptr<SpriteLayer> sprites; // null without large ones
    bool new_sprites = false;              // whether some tiles of them are not on the graphics card yet
    std::vector<std::uint8_t> stale_tiles; // these
    Picture picture;
    Layout layout;
    std::vector<std::uint8_t> layer; // bottom row first, 24 bits
    int layer_width = 0;
    bool found = false;

    std::string name;
    PFN_vkGetInstanceProcAddr get = nullptr;
#define DECLARE(function) PFN_vk##function function = nullptr;
    INSTANCE_FUNCTIONS(DECLARE)
    DEVICE_FUNCTIONS(DECLARE)
#undef DECLARE
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice card = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memories{};
    std::uint32_t family = 0;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkCommandPool commands = VK_NULL_HANDLE;
    VkRenderPass edges_pass = VK_NULL_HANDLE, colour_pass = VK_NULL_HANDLE, window_pass = VK_NULL_HANDLE;
    VkPipelineCache shaders = VK_NULL_HANDLE; // only while the pipelines are made
    VkPipeline smooth_pipeline = VK_NULL_HANDLE, edges_pipeline = VK_NULL_HANDLE, enlarge_pipeline = VK_NULL_HANDLE, finish_pipeline = VK_NULL_HANDLE;

    VkSurfaceFormatKHR format{};
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    VkExtent2D extent{};
    int made_for_width = 0, made_for_height = 0; // the window's size at that time
    struct Screen {
        VkImageView view;
        VkFramebuffer target;
        VkSemaphore drawn;
    };
    std::vector<Screen> screens;

    struct Frame {
        VkCommandBuffer buffer = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        VkSemaphore ready = VK_NULL_HANDLE;
        VkDescriptorSet set = VK_NULL_HANDLE;
        Buffer settings, upload, corners;
    };
    std::array<Frame, 2> frames;
    std::size_t next_frame = 0;

    Texture source, in_front, smooth, edges, large, icons, panel, sprite_art, bar, nothing;
    bool bar_shown = false;
    int bar_left = 0, bar_top = 0;
    bool new_source = false, enlarge = false, panel_open = false;
    struct Loaded { // pictures of the scenery
        std::weak_ptr<Scenery::Art> art;
        Texture colours, team;
    };
    std::vector<Loaded> loaded;
    std::vector<Texture> spare; // for pictures of the same size, such as the next one of a film
    Buffer large_upload;

    std::thread thread;

    ~Work() { release(); }

    // Setting up

    void open(const System& system, bool slow) {
        get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(system.get_instance_proc_addr);
        const auto CreateInstance = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
        if (!CreateInstance) throw std::runtime_error("the Vulkan library is not usable");
        VkApplicationInfo about{};
        about.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        about.pApplicationName = "F1 Manager Professional";
        // Ray tracing and FSR need more than the first version, and only they do.
        about.apiVersion = VK_API_VERSION_1_0;
        const auto version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(get(nullptr, "vkEnumerateInstanceVersion"));
        if (std::uint32_t newest = 0; version && version(&newest) == VK_SUCCESS && newest >= VK_API_VERSION_1_2)
            about.apiVersion = newest >= VK_API_VERSION_1_3 ? VK_API_VERSION_1_3 : VK_API_VERSION_1_2;
        const bool new_enough = about.apiVersion >= VK_API_VERSION_1_2;
        std::vector<const char*> extensions;
        for (const auto& extension : system.extensions) extensions.push_back(extension.c_str());
        const auto more = new_enough ? known_extensions(Enlarger::instance_extensions(system.enlargers)) : std::vector<std::string>{};
        for (const auto& extension : more)
            if (std::none_of(extensions.begin(), extensions.end(), [&](const char* e) { return extension == e; })) extensions.push_back(extension.c_str());
        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &about;
        info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();
        check(CreateInstance(&info, nullptr, &instance), "vkCreateInstance");
#define LOAD(function)                                                                                 \
    function = reinterpret_cast<PFN_vk##function>(get(instance, "vk" #function));                      \
    if (!function) throw std::runtime_error("the Vulkan library has no vk" #function);
        INSTANCE_FUNCTIONS(LOAD)
#undef LOAD
        const auto made = system.new_surface(instance);
        std::memcpy(&surface, &made, sizeof surface);
        if (!surface) throw std::runtime_error("the window does not support Vulkan");
        choose_card(slow);
        can_trace = new_enough && Rays::possible({instance, card, get});
        look_for_enlarger(system.enlargers, slow);
        open_card(system.enlargers);
        const auto known = open_shaders(system.shaders);
        make_passes_and_pipelines();
        make_frames();
        open_view();
        open_rays();
        open_enlarger(system.enlargers);
        keep_shaders(system.shaders, known);
        for (auto* texture : {&source, &in_front, &icons, &panel, &sprite_art, &bar, &nothing}) *texture = make(1, 1, VK_FORMAT_R8G8B8A8_UNORM, false);
        const std::uint8_t black[4] = {};
        for (auto* texture : {&source, &in_front, &icons, &panel, &sprite_art, &bar, &nothing}) load(*texture, black, sizeof black);
        need_target(smooth, 1, 1, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
        need_target(edges, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, edges_pass);
        need_target(large, 1, 1, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
        load_icons();
    }

    // Those of the wanted ones that the Vulkan library has.
    std::vector<std::string> known_extensions(std::vector<std::string> wanted) const {
        if (wanted.empty()) return wanted;
        const auto list = reinterpret_cast<PFN_vkEnumerateInstanceExtensionProperties>(get(nullptr, "vkEnumerateInstanceExtensionProperties"));
        std::uint32_t count = 0;
        if (!list || list(nullptr, &count, nullptr) != VK_SUCCESS) return {};
        std::vector<VkExtensionProperties> all(count);
        if (list(nullptr, &count, all.data()) < 0) return {};
        wanted.erase(std::remove_if(wanted.begin(), wanted.end(), [&](const auto& name) {
            return std::none_of(all.begin(), all.end(), [&](const auto& e) { return name == e.extensionName; });
        }), wanted.end());
        return wanted;
    }

    void choose_card(bool slow) {
        std::uint32_t count = 0;
        check(EnumeratePhysicalDevices(instance, &count, nullptr), "vkEnumeratePhysicalDevices");
        std::vector<VkPhysicalDevice> cards(count);
        check(EnumeratePhysicalDevices(instance, &count, cards.data()), "vkEnumeratePhysicalDevices");
        int best = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            VkPhysicalDeviceProperties about;
            GetPhysicalDeviceProperties(cards[i], &about);
            int worth = 1;
            switch (about.deviceType) {
            case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: worth = 4; break;
            case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: worth = 3; break;
            case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: worth = 2; break;
            case VK_PHYSICAL_DEVICE_TYPE_CPU: worth = slow ? 5 : 0; break;
            default: break;
            }
            if (worth <= best) continue;
            std::uint32_t extensions = 0;
            EnumerateDeviceExtensionProperties(cards[i], nullptr, &extensions, nullptr);
            std::vector<VkExtensionProperties> all(extensions);
            EnumerateDeviceExtensionProperties(cards[i], nullptr, &extensions, all.data());
            if (std::none_of(all.begin(), all.end(), [](const auto& e) { return !std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME); })) continue;
            std::uint32_t families = 0;
            GetPhysicalDeviceQueueFamilyProperties(cards[i], &families, nullptr);
            std::vector<VkQueueFamilyProperties> kinds(families);
            GetPhysicalDeviceQueueFamilyProperties(cards[i], &families, kinds.data());
            for (std::uint32_t f = 0; f < families; ++f) {
                VkBool32 shows = VK_FALSE;
                if (!(kinds[f].queueFlags & VK_QUEUE_GRAPHICS_BIT) || GetPhysicalDeviceSurfaceSupportKHR(cards[i], f, surface, &shows) != VK_SUCCESS || !shows) continue;
                best = worth, card = cards[i], family = f, name = about.deviceName;
                break;
            }
        }
        if (!card) throw std::runtime_error("no graphics card with Vulkan found");
    }

    void open_card(const std::filesystem::path& enlargers) {
        GetPhysicalDeviceMemoryProperties(card, &memories);
        VkPhysicalDeviceFeatures can;
        GetPhysicalDeviceFeatures(card, &can);
        smooth_ground = can.samplerAnisotropy;
        VkPhysicalDeviceFeatures wanted{};
        wanted.samplerAnisotropy = can.samplerAnisotropy;
        const float priority = 1;
        VkDeviceQueueCreateInfo queues{};
        queues.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queues.queueFamilyIndex = family;
        queues.queueCount = 1;
        queues.pQueuePriorities = &priority;
        std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        Rays::Features for_rays;
        if (can_trace) extensions.insert(extensions.end(), Rays::extensions().begin(), Rays::extensions().end());
        VkDeviceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queues;
        info.pNext = can_trace ? Rays::features(for_rays) : nullptr;
        const auto least = extensions;
        Rays::Features also_for_enlarger;
        Enlarger::Extras extras;
        extras.basic = wanted;
        const bool enlarges = can_trace && enlarger_state == enlarging::State::ready;
        if (enlarges) {
            info.pNext = Rays::features(also_for_enlarger);
            Enlarger::ask(extras, also_for_enlarger, {instance, card, get}, enlarger_kind, enlargers);
            for (const auto& name : extras.extensions)
                if (std::none_of(extensions.begin(), extensions.end(), [&](const char* e) { return name == e; })) extensions.push_back(name.c_str());
        }
        info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        info.pEnabledFeatures = enlarges ? &extras.basic : &wanted;
        info.ppEnabledExtensionNames = extensions.data();
        auto opened = CreateDevice(card, &info, nullptr, &device);
        if (opened < 0 && enlarges) {
            give_up_enlarger(std::runtime_error("vkCreateDevice failed (" + std::to_string(opened) + ")"));
            info.pNext = Rays::features(for_rays);
            info.pEnabledFeatures = &wanted;
            info.enabledExtensionCount = static_cast<std::uint32_t>(least.size());
            opened = CreateDevice(card, &info, nullptr, &device);
        }
        if (opened < 0 && can_trace) { // all else works without rays
            can_trace = false;
            info.pNext = nullptr;
            info.enabledExtensionCount = 1;
            opened = CreateDevice(card, &info, nullptr, &device);
        }
        check(opened, "vkCreateDevice");
#define LOAD(function)                                                                                 \
    function = reinterpret_cast<PFN_vk##function>(GetDeviceProcAddr(device, "vk" #function));          \
    if (!function) throw std::runtime_error("the graphics driver has no vk" #function);
        DEVICE_FUNCTIONS(LOAD)
#undef LOAD
        GetDeviceQueue(device, family, 0, &queue);

        std::uint32_t count = 0;
        check(GetPhysicalDeviceSurfaceFormatsKHR(card, surface, &count, nullptr), "vkGetPhysicalDeviceSurfaceFormatsKHR");
        std::vector<VkSurfaceFormatKHR> formats(count);
        check(GetPhysicalDeviceSurfaceFormatsKHR(card, surface, &count, formats.data()), "vkGetPhysicalDeviceSurfaceFormatsKHR");
        if (formats.empty()) throw std::runtime_error("the window has no format");
        // The shaders work with the values of the picture, so none that converts them.
        format = formats[0];
        for (const auto& f : formats) {
            if (f.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR || (f.format != VK_FORMAT_B8G8R8A8_UNORM && f.format != VK_FORMAT_R8G8B8A8_UNORM)) continue;
            format = f;
            break;
        }
        if (format.format == VK_FORMAT_UNDEFINED) format.format = VK_FORMAT_B8G8R8A8_UNORM; // means any
    }

    VkRenderPass make_pass(VkFormat of, VkImageLayout after) {
        VkAttachmentDescription picture{};
        picture.format = of;
        picture.samples = VK_SAMPLE_COUNT_1_BIT;
        picture.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        picture.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        picture.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        picture.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        picture.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        picture.finalLayout = after;
        const VkAttachmentReference reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription drawing{};
        drawing.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        drawing.colorAttachmentCount = 1;
        drawing.pColorAttachments = &reference;
        // After everything that read or drew the picture, and before all that reads it.
        VkSubpassDependency order[2]{};
        order[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        order[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        order[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        order[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        order[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        order[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        order[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        order[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        order[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        order[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 1;
        info.pAttachments = &picture;
        info.subpassCount = 1;
        info.pSubpasses = &drawing;
        info.dependencyCount = 2;
        info.pDependencies = order;
        VkRenderPass pass;
        check(CreateRenderPass(device, &info, nullptr, &pass), "vkCreateRenderPass");
        return pass;
    }

    template <std::size_t size>
    VkShaderModule make_shader(const std::uint32_t (&code)[size]) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = sizeof code;
        info.pCode = code;
        VkShaderModule shader;
        check(CreateShaderModule(device, &info, nullptr, &shader), "vkCreateShaderModule");
        return shader;
    }

    // With a description of its corners it draws the 3D view: with the distance and several samples.
    VkPipeline make_pipeline(VkShaderModule corners, VkShaderModule colours, VkRenderPass pass, VkPipelineLayout reads, const VkPipelineVertexInputStateCreateInfo* view_input = nullptr) {
        VkPipelineShaderStageCreateInfo stages[2]{};
        for (auto& stage : stages) stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, stage.pName = "main";
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT, stages[0].module = corners;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT, stages[1].module = colours;
        VkPipelineVertexInputStateCreateInfo input{};
        input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        VkPipelineInputAssemblyStateCreateInfo shape{};
        shape.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        shape.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        view.viewportCount = view.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{};
        raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo samples{};
        samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        samples.rasterizationSamples = view_input ? view_samples : VK_SAMPLE_COUNT_1_BIT;
        samples.alphaToCoverageEnable = view_input != nullptr;
        VkPipelineDepthStencilStateCreateInfo distance{};
        distance.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        distance.depthTestEnable = distance.depthWriteEnable = VK_TRUE;
        distance.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        VkPipelineColorBlendAttachmentState all{};
        all.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{};
        blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend.attachmentCount = 1;
        blend.pAttachments = &all;
        const VkDynamicState set_later[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{};
        dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = set_later;
        VkGraphicsPipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        info.stageCount = 2;
        info.pStages = stages;
        info.pVertexInputState = view_input ? view_input : &input;
        info.pDepthStencilState = view_input ? &distance : nullptr;
        info.pInputAssemblyState = &shape;
        info.pViewportState = &view;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = reads;
        info.renderPass = pass;
        VkPipeline pipeline;
        check(CreateGraphicsPipelines(device, shaders, 1, &info, nullptr, &pipeline), "vkCreateGraphicsPipelines");
        return pipeline;
    }

    // Drivers compile the shaders for their card, which takes a moment. The
    // result is kept in a file, after a checksum, because not every driver
    // copes with a damaged one. It is of use to the same driver and card only.
    static std::uint64_t checksum(const std::vector<char>& bytes) {
        std::uint64_t sum = 0xcbf29ce484222325; // FNV-1a
        for (const char c : bytes) sum = (sum ^ static_cast<unsigned char>(c)) * 0x100000001b3;
        return sum;
    }
    std::vector<char> open_shaders(const std::filesystem::path& file) {
        std::vector<char> known;
        if (std::ifstream in(file, std::ios::binary); in) {
            std::uint64_t sum = 0;
            in.read(reinterpret_cast<char*>(&sum), sizeof sum);
            known.assign(std::istreambuf_iterator<char>(in), {});
            VkPhysicalDeviceProperties about;
            GetPhysicalDeviceProperties(card, &about);
            // Length, version, maker, card and driver.
            std::uint32_t head[4]{};
            constexpr std::size_t size = sizeof head + VK_UUID_SIZE;
            if (known.size() >= size) std::memcpy(head, known.data(), sizeof head);
            if (known.size() < size || checksum(known) != sum || head[0] != size || head[1] != VK_PIPELINE_CACHE_HEADER_VERSION_ONE || head[2] != about.vendorID ||
                head[3] != about.deviceID || std::memcmp(known.data() + sizeof head, about.pipelineCacheUUID, VK_UUID_SIZE) != 0)
                known.clear();
        }
        VkPipelineCacheCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
        info.initialDataSize = known.size();
        info.pInitialData = known.data();
        if (CreatePipelineCache(device, &info, nullptr, &shaders) != VK_SUCCESS) shaders = VK_NULL_HANDLE; // works without
        return known;
    }
    void keep_shaders(const std::filesystem::path& file, const std::vector<char>& known) {
        if (!shaders) return;
        std::size_t size = 0;
        std::vector<char> bytes;
        if (GetPipelineCacheData(device, shaders, &size, nullptr) == VK_SUCCESS && size) {
            bytes.resize(size);
            if (GetPipelineCacheData(device, shaders, &size, bytes.data()) != VK_SUCCESS) size = 0;
            bytes.resize(size);
        }
        DestroyPipelineCache(device, shaders, nullptr);
        shaders = VK_NULL_HANDLE;
        if (file.empty() || bytes.empty() || bytes == known) return;
        std::error_code error;
        std::filesystem::create_directories(file.parent_path(), error);
        auto unfinished = file;
        unfinished += ".new";
        const auto sum = checksum(bytes);
        std::ofstream out(unfinished, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&sum), sizeof sum).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (out) std::filesystem::rename(unfinished, file, error);
        if (!out || error) std::filesystem::remove(unfinished, error);
    }

    void make_passes_and_pipelines() {
        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(CreateSampler(device, &sampling, nullptr, &sampler), "vkCreateSampler");

        // All shaders share one set of what they read.
        VkDescriptorSetLayoutBinding bindings[binding_count]{};
        for (std::uint32_t i = 0; i < binding_count; ++i) {
            bindings[i].binding = i;
            bindings[i].descriptorType = i == settings_at ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            bindings[i].descriptorCount = i == art_at || i == team_at ? arts : 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        set.bindingCount = binding_count;
        set.pBindings = bindings;
        check(CreateDescriptorSetLayout(device, &set, nullptr, &set_layout), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange size{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 2 * sizeof(float)};
        VkPipelineLayoutCreateInfo layouts{};
        layouts.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layouts.setLayoutCount = 1;
        layouts.pSetLayouts = &set_layout;
        layouts.pushConstantRangeCount = 1;
        layouts.pPushConstantRanges = &size;
        check(CreatePipelineLayout(device, &layouts, nullptr, &pipeline_layout), "vkCreatePipelineLayout");

        colour_pass = make_pass(VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        edges_pass = make_pass(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        window_pass = make_pass(format.format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        const auto corners = make_shader(screen_shader);
        const auto pipeline = [&](const auto& code, VkRenderPass pass) {
            const auto shader = make_shader(code);
            const auto result = make_pipeline(corners, shader, pass, pipeline_layout);
            DestroyShaderModule(device, shader, nullptr);
            return result;
        };
        smooth_pipeline = pipeline(smooth_shader, colour_pass);
        edges_pipeline = pipeline(edges_shader, edges_pass);
        enlarge_pipeline = pipeline(enlarge_shader, colour_pass);
        finish_pipeline = pipeline(finish_shader, window_pass);
        DestroyShaderModule(device, corners, nullptr);
    }

    VkSemaphore make_semaphore() {
        VkSemaphoreCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkSemaphore semaphore;
        check(CreateSemaphore(device, &info, nullptr, &semaphore), "vkCreateSemaphore");
        return semaphore;
    }

    void make_frames() {
        const auto count = static_cast<std::uint32_t>(frames.size());
        VkCommandPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pool.queueFamilyIndex = family;
        check(CreateCommandPool(device, &pool, nullptr, &commands), "vkCreateCommandPool");
        const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count}, {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, count * textures_in_set}};
        VkDescriptorPoolCreateInfo sets{};
        sets.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        sets.maxSets = count;
        sets.poolSizeCount = 2;
        sets.pPoolSizes = sizes;
        check(CreateDescriptorPool(device, &sets, nullptr, &descriptors), "vkCreateDescriptorPool");
        for (auto& frame : frames) {
            VkCommandBufferAllocateInfo buffer{};
            buffer.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            buffer.commandPool = commands;
            buffer.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            buffer.commandBufferCount = 1;
            check(AllocateCommandBuffers(device, &buffer, &frame.buffer), "vkAllocateCommandBuffers");
            VkFenceCreateInfo fence{};
            fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            check(CreateFence(device, &fence, nullptr, &frame.done), "vkCreateFence");
            frame.ready = make_semaphore();
            VkDescriptorSetAllocateInfo set{};
            set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            set.descriptorPool = descriptors;
            set.descriptorSetCount = 1;
            set.pSetLayouts = &set_layout;
            check(AllocateDescriptorSets(device, &set, &frame.set), "vkAllocateDescriptorSets");
            need_buffer(frame.settings, sizeof(Settings), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        }
    }

    // Memory

    VkDeviceMemory allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags wanted, VkMemoryPropertyFlags required) {
        for (const auto flags : {wanted, required}) {
            for (std::uint32_t i = 0; i < memories.memoryTypeCount; ++i) {
                if (!(needs.memoryTypeBits >> i & 1) || (memories.memoryTypes[i].propertyFlags & flags) != flags) continue;
                VkMemoryAllocateInfo info{};
                info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                info.allocationSize = needs.size;
                info.memoryTypeIndex = i;
                VkDeviceMemory memory;
                if (AllocateMemory(device, &info, nullptr, &memory) == VK_SUCCESS) return memory;
            }
        }
        throw std::runtime_error("the graphics card has no memory left");
    }

    // The previous content of the buffer is lost when it is too small.
    void need_buffer(Buffer& buffer, VkDeviceSize size, VkBufferUsageFlags use, VkDeviceSize least = 0) {
        if (buffer.size >= (least ? least : size)) return; // "least" is enough for one that is there
        destroy(buffer);
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = size;
        info.usage = use;
        check(CreateBuffer(device, &info, nullptr, &buffer.buffer), "vkCreateBuffer");
        VkMemoryRequirements needs;
        GetBufferMemoryRequirements(device, buffer.buffer, &needs);
        constexpr VkMemoryPropertyFlags shared = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        buffer.memory = allocate(needs, shared, shared);
        check(BindBufferMemory(device, buffer.buffer, buffer.memory, 0), "vkBindBufferMemory");
        void* bytes = nullptr;
        check(MapMemory(device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &bytes), "vkMapMemory");
        buffer.bytes = static_cast<std::uint8_t*>(bytes);
        buffer.size = size;
    }
    void destroy(Buffer& buffer) {
        if (buffer.buffer) DestroyBuffer(device, buffer.buffer, nullptr);
        if (buffer.memory) FreeMemory(device, buffer.memory, nullptr);
        buffer = {};
    }

    VkImageView make_view(VkImage image, VkFormat of, std::uint32_t sizes = 1) {
        VkImageViewCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        info.image = image;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = of;
        info.subresourceRange = {static_cast<VkImageAspectFlags>(of == depth_format ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, sizes, 0, 1};
        VkImageView view;
        check(CreateImageView(device, &info, nullptr, &view), "vkCreateImageView");
        return view;
    }

    VkFramebuffer make_target(VkImageView view, VkRenderPass pass, std::uint32_t width, std::uint32_t height) {
        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = pass;
        info.attachmentCount = 1;
        info.pAttachments = &view;
        info.width = width;
        info.height = height;
        info.layers = 1;
        VkFramebuffer target;
        check(CreateFramebuffer(device, &info, nullptr, &target), "vkCreateFramebuffer");
        return target;
    }

    Texture make(int width, int height, VkFormat of, bool drawn, std::uint32_t sizes = 1, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, VkImageUsageFlags more = 0) {
        Texture texture;
        texture.format = of, texture.width = width, texture.height = height, texture.sizes = sizes;
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = of;
        info.extent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        info.mipLevels = sizes;
        info.arrayLayers = 1;
        info.samples = samples;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | more;
        if (of == depth_format) info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        else if (samples != VK_SAMPLE_COUNT_1_BIT) info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        else info.usage |= static_cast<VkImageUsageFlags>(drawn ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(CreateImage(device, &info, nullptr, &texture.image), "vkCreateImage");
        try {
            VkMemoryRequirements needs;
            GetImageMemoryRequirements(device, texture.image, &needs);
            texture.memory = allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
            check(BindImageMemory(device, texture.image, texture.memory, 0), "vkBindImageMemory");
            texture.view = make_view(texture.image, of, sizes);
        } catch (...) {
            destroy(texture);
            throw;
        }
        return texture;
    }
    // Nothing may still draw with it.
    void destroy(Texture& texture) {
        if (texture.target) DestroyFramebuffer(device, texture.target, nullptr);
        if (texture.view) DestroyImageView(device, texture.view, nullptr);
        if (texture.image) DestroyImage(device, texture.image, nullptr);
        if (texture.memory) FreeMemory(device, texture.memory, nullptr);
        texture = {};
    }

    // Both make the texture again when its size is not the wanted one.
    bool need(Texture& texture, int width, int height, VkFormat of) {
        if (texture.image && texture.width == width && texture.height == height && texture.format == of) return false;
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        destroy(texture);
        texture = make(width, height, of, false);
        return true;
    }
    void need_target(Texture& texture, int width, int height, VkFormat of, VkRenderPass pass) {
        if (texture.image && texture.width == width && texture.height == height) return;
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        destroy(texture);
        texture = make(width, height, of, true);
        texture.target = make_target(texture.view, pass, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
        // It may be in the set before anything was drawn on it.
        at_once([&](VkCommandBuffer buffer) { move(buffer, texture, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); });
    }

    void move(VkCommandBuffer buffer, const Texture& texture, VkImageLayout from, VkImageLayout to) {
        const bool before = to == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.srcAccessMask = before ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = before ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, texture.sizes, 0, 1};
        // A frame drawn earlier may still read the texture.
        CmdPipelineBarrier(buffer, before ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
                           before ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    void copy(VkCommandBuffer buffer, const Buffer& from, VkDeviceSize offset, const Texture& to) {
        move(buffer, to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy region{};
        region.bufferOffset = offset;
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {static_cast<std::uint32_t>(to.width), static_cast<std::uint32_t>(to.height), 1};
        CmdCopyBufferToImage(buffer, from.buffer, to.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        move(buffer, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    void begin(VkCommandBuffer buffer) {
        VkCommandBufferBeginInfo info{};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(BeginCommandBuffer(buffer, &info), "vkBeginCommandBuffer");
    }

    void wait(const Frame& frame) { check(WaitForFences(device, 1, &frame.done, VK_TRUE, UINT64_MAX), "vkWaitForFences"); }

    // Runs commands and waits for them. Only between frames.
    template <class Commands>
    void at_once(const Commands& record) {
        auto& frame = frames[next_frame];
        wait(frame);
        begin(frame.buffer);
        record(frame.buffer);
        check(EndCommandBuffer(frame.buffer), "vkEndCommandBuffer");
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &frame.buffer;
        check(ResetFences(device, 1, &frame.done), "vkResetFences");
        check(QueueSubmit(queue, 1, &submit, frame.done), "vkQueueSubmit");
        wait(frame);
    }

    // For textures that rarely change.
    void load(const Texture& texture, const void* bytes, std::size_t size) {
        need_buffer(large_upload, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(large_upload.bytes, bytes, size);
        at_once([&](VkCommandBuffer buffer) { copy(buffer, large_upload, 0, texture); });
    }

    void load_icons() {
        if (!scenery) return;
        // Light counts as much as it covers.
        const auto& from = scenery->icons();
        std::vector<std::uint8_t> pixels;
        for (std::size_t i = 0; i + 2 < from.size(); i += 3)
            for (const int value : {from[i] * from[i + 1] / 255, static_cast<int>(from[i + 1]), static_cast<int>(from[i + 2]), 255})
                pixels.push_back(static_cast<std::uint8_t>(value));
        need(icons, (Scenery::game_width - Scenery::icon_left) * Scenery::icon_scale, Scenery::icon_height * Scenery::icon_scale, VK_FORMAT_R8G8B8A8_UNORM);
        load(icons, pixels.data(), pixels.size());
    }

    // The pictures of the scenery on the graphics card. They stay there as long as the scenery keeps them.
    const Loaded* find(const std::shared_ptr<Scenery::Art>& art) {
        if (!art) return nullptr;
        for (const auto& l : loaded)
            if (l.art.lock() == art) return &l;
        const auto put = [this](int width, int height, VkFormat of, std::vector<std::uint8_t>& bytes) {
            Texture texture;
            const auto same = std::find_if(spare.begin(), spare.end(), [&](const auto& s) { return s.width == width && s.height == height && s.format == of; });
            if (same != spare.end()) {
                texture = *same;
                spare.erase(same);
            } else {
                texture = make(width, height, of, false);
            }
            load(texture, bytes.data(), bytes.size());
            std::vector<std::uint8_t>().swap(bytes); // gives the memory back
            return texture;
        };
        loaded.push_back({art, {}, {}});
        auto& result = loaded.back();
        result.colours = put(art->width, art->height, VK_FORMAT_R8G8B8A8_UNORM, art->colours);
        if (!art->team.empty()) result.team = put(art->width, art->height, VK_FORMAT_R8G8_UNORM, art->team);
        return &result;
    }

    void drop_unused() {
        for (std::size_t i = loaded.size(); i-- > 0;) {
            if (!loaded[i].art.expired()) continue;
            for (const auto* texture : {&loaded[i].colours, &loaded[i].team})
                if (texture->image) spare.push_back(*texture);
            loaded.erase(loaded.begin() + static_cast<std::ptrdiff_t>(i));
        }
        constexpr std::size_t most = 4;
        if (spare.size() <= most) return;
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        while (spare.size() > most) destroy(spare.front()), spare.erase(spare.begin());
    }

    // Ray tracing for the 3D view, on cards that can do it: see Rays

    std::atomic<bool> can_trace{false}; // the game's thread also looks at it
    std::unique_ptr<Rays> rays;
    Rays::View ray_view;     // of the view being drawn; no world without rays
    Texture traced;          // the finished picture, which belongs to "rays"
    bool show_traced = false;

    void open_rays() {
        if (!can_trace) return;
        try {
            rays = std::make_unique<Rays>(Rays::Card{instance, card, get}, device, queue, family, GetDeviceProcAddr, shaders);
        } catch (const std::exception& e) {
            give_up_rays(e);
        }
    }
    void give_up_rays(const std::exception& e) {
        std::fprintf(stderr, "No ray tracing: %s\n", e.what());
        can_trace = false;
        ray_view = {};
        show_traced = false;
        if (enlarger) give_up_enlarger(e); // it cannot do without them
        if (DeviceWaitIdle(device) == VK_SUCCESS) rays.reset();
    }

    // DLSS or FSR for the 3D view, on cards that can do it: see Enlarger

    std::atomic<enlarging::Kind> enlarger_kind{enlarging::Kind::none}; // the game's thread also looks at these
    std::atomic<enlarging::State> enlarger_state{enlarging::State::no_card};
    std::unique_ptr<Enlarger> enlarger;
    std::mutex enlarger_texts;
    std::string enlarger_name, enlarger_why;
    std::atomic<enlarging::State> without_dlss{enlarging::State::no_card};
    Texture enlarged;
    using Clock = std::chrono::steady_clock;
    Clock::time_point last_step{}, next_sharper{};
    unsigned steps = 0;
    int sharper_left = 0;          // how often to draw a view that stands still again, which makes it sharper
    bool make_sharper = false;     // now
    bool view_went_wrong = false;  // while it was drawn, so that it must be done again

    void look_for_enlarger(const std::filesystem::path& folder, bool slow) {
        VkPhysicalDeviceProperties about;
        GetPhysicalDeviceProperties(card, &about);
        const auto found = Enlarger::look(about, can_trace, folder, slow);
        enlarger_kind = found.kind, enlarger_state = found.state, without_dlss = found.dlss;
    }
    void open_enlarger(const std::filesystem::path& folder) {
        if (enlarger_state != enlarging::State::ready) return;
        try {
            if (!rays) throw std::runtime_error("no ray tracing");
            enlarger = Enlarger::open(enlarger_kind, {instance, card, get}, device, GetDeviceProcAddr, folder);
            const std::lock_guard lock(enlarger_texts);
            enlarger_name = enlarger->name();
        } catch (const std::exception& e) {
            give_up_enlarger(e);
        }
    }
    void give_up_enlarger(const std::exception& e) {
        std::fprintf(stderr, "The 3D view is drawn at its full size: %s\n", e.what());
        {
            const std::lock_guard lock(enlarger_texts);
            enlarger_why = e.what();
        }
        enlarger_state = enlarging::State::failed; // the rest of it goes before the next view
    }
    bool enlarging() const { return layout.enlarging.on && enlarger && enlarger_state == enlarging::State::ready && can_trace && rays && view.scene && view.scene->world; }

    // How many different ones there are: more for smaller pictures.
    int shifts() const {
        const float ratio = Enlarger::ratio(layout.enlarging.mode);
        return static_cast<int>(std::ceil(8 * ratio * ratio));
    }
    // How far the next picture is off its place: parts of a pixel, spread evenly.
    std::array<float, 2> next_shift() {
        const unsigned number = steps++ % static_cast<unsigned>(shifts()) + 1;
        const auto spread = [number](unsigned base) { // the sequence of Halton
            float part = 1, sum = 0;
            for (unsigned rest = number; rest; rest /= base) part /= static_cast<float>(base), sum += part * static_cast<float>(rest % base);
            return sum - 0.5f;
        };
        return {spread(2), spread(3)};
    }

    void prepare_enlarger() {
        if (!enlarging() || !ray_view.world) return;
        try {
            const int width = view_box[2], height = view_box[3];
            if (enlarged.width != width || enlarged.height != height) {
                check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
                destroy(enlarged);
                enlarged = make(width, height, VK_FORMAT_R16G16B16A16_SFLOAT, false, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_USAGE_STORAGE_BIT);
                enlarger_size = {};
            }
            const Enlarger::Size size{view_art.width, view_art.height, width, height, layout.enlarging.mode};
            if (size == enlarger_size) return;
            check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
            enlarger->prepare(size);
            enlarger_size = size;
        } catch (const std::exception& e) {
            give_up_enlarger(e);
        }
    }
    Enlarger::Size enlarger_size;

    void draw_enlarged(VkCommandBuffer buffer, const std::array<float, 2>& shift) {
        VkImageMemoryBarrier barrier{};
        barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = enlarged.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        // The frame before may still show it, and write what it remembers.
        VkMemoryBarrier remembered{};
        remembered.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        remembered.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        remembered.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &remembered, 0, nullptr, 1,
                           &barrier);
        const auto now = Clock::now();
        Enlarger::Step step;
        step.colours = rays->finished(), step.distances = rays->distances(), step.motion = rays->motion();
        step.result = {enlarged.image, enlarged.view, enlarged.format};
        step.right = shift[0], step.down = shift[1];
        step.milliseconds = std::clamp(std::chrono::duration<float, std::milli>(now - last_step).count(), 1.0f, 200.0f);
        step.height_seen = 2 * std::atan(ray_view.world->half_height);
        step.cut = rays->cut();
        last_step = now;
        enlarger->record(buffer, step);
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    // After the corners of the view are made.
    void prepare_rays(float aspect) {
        ray_view = {};
        const auto& scene = *view.scene;
        if (!(layout.rays.on || enlarging()) || !can_trace || !rays || !scene.world) return;
        try {
            auto& to = ray_view;
            to.aspect = aspect;
            const auto add = [&](const ViewTexture* texture, bool sky) { to.images.push_back({texture->art.view, sky ? sky_sampler : repeating, texture->light}); };
            if (scene.sky) {
                add(view_texture(scene.sky, true), true);
                const auto wide = static_cast<float>(scene.width), high = static_cast<float>(scene.height);
                const auto sky_width = static_cast<float>(scene.sky->width), sky_height = static_cast<float>(scene.sky->height);
                to.sky = to.sky_seen = true;
                // As the view shows it, see prepare_view.
                to.sky_x = (wide / 2 + static_cast<float>(scene.sky_x)) / sky_width, to.sky_y = (high / 2 + static_cast<float>(scene.sky_y)) / sky_height;
                to.sky_width = aspect * high / sky_width, to.sky_height = high / sky_height;
                to.below_sky = view_palette[scene.below_sky];
                float count = 0;
                for (std::size_t i = 0; i < scene.sky->numbers.size(); i += 97, ++count)
                    for (std::size_t c = 0; c < 3; ++c) to.sky_light[c] += view_palette[scene.sky->numbers[i]][c];
                for (auto& c : to.sky_light) c /= std::max(count, 1.0f);
            } else {
                to.sky_light = to.below_sky = {0.55f, 0.65f, 0.8f};
            }
            std::unordered_map<std::uint64_t, int> images; // by checksum
            for (const auto& material : scene.world->materials) {
                int image = -1;
                if (material.texture) {
                    const auto known = images.find(material.texture->checksum);
                    if (known != images.end()) image = known->second;
                    else if (to.images.size() < Rays::most_images) {
                        image = static_cast<int>(to.images.size());
                        add(view_texture(material.texture, false, false), false);
                        images.emplace(material.texture->checksum, image);
                    }
                }
                to.image_of.push_back(image);
                to.plain.push_back(view_palette[material.number]);
            }
            to.world = scene.world;
            rays->prepare(to, view_art.view, view_art.width, view_art.height);
        } catch (const std::exception& e) {
            give_up_rays(e);
        }
    }

    // The 3D view of the track, which comes as triangles: see Scene

    std::unique_ptr<SceneArt> scene_art;
    bool smooth_ground = false; // whether the card can sharpen textures seen at a flat angle
    std::atomic<bool> can_view{false}; // the game's thread also looks at it
    VkSampler repeating = VK_NULL_HANDLE, sky_sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout one_texture = VK_NULL_HANDLE;
    VkDescriptorPool view_descriptors = VK_NULL_HANDLE;
    VkPipelineLayout view_layout = VK_NULL_HANDLE;
    VkRenderPass view_pass = VK_NULL_HANDLE;
    VkPipeline view_pipeline = VK_NULL_HANDLE;
    Texture view_samples_art, view_depth, view_art, view_mask; // the first two have several samples for each pixel
    ShownScene view;
    std::vector<std::uint8_t> view_shows;                      // see scene::visible
    std::int32_t view_box[4] = {};                             // in the picture, wings included
    bool new_mask = false, new_view = false;
    SceneArt::Palette view_palette{};
    struct ViewTexture {
        Texture art;
        VkDescriptorSet set = VK_NULL_HANDLE;
        std::shared_ptr<const SceneTexture> from;
        std::vector<std::uint8_t> used;        // which numbers of colours it has
        SceneArt::Palette made_for{};          // when it has the colours of the game
        std::array<float, 256> amounts{};      // of the pixels of each colour, when the game made it darker
        std::array<float, 3> light{1, 1, 1};   // from those to the ones of now
        const SpriteArt::Look* look = nullptr; // of the large one, once that is here
        std::uint64_t last_use = 0;
        bool ordered = false;                  // the large one
        std::size_t bytes = 0;
    };
    std::unordered_map<std::uint64_t, ViewTexture> view_textures; // by checksum
    std::uint64_t view_number = 0;
    std::size_t view_bytes = 0; // of all of them
    static constexpr std::size_t most_view_bytes = 768u << 20, most_view_textures = 1024;
    struct ViewCorner {
        float position[4], at[2], light[3];
    };
    struct ViewRun {
        const ViewTexture* texture;
        std::uint32_t first, count;
    };
    std::vector<ViewCorner> view_corners;
    std::vector<ViewRun> view_runs;

    bool view_shown() const { return can_view && layout.filter == 0 && view.scene && view_art.target; }
    bool full() const { return layout.full && view_shown(); }
    // Whether there is a screen to widen: its frame has to be that of the scenery.
    bool wide() const { return layout.wide && !layout.full && can_view && layout.filter == 0 && view.scene && found && layout.wing > 0; }
    bool art_is_coming() const { return view_shown() && scene_art->waiting(); }

    // Without this everything else works, so failures do not matter.
    void open_view() {
        view_mask = make(1, 1, VK_FORMAT_R8_UNORM, false);
        const std::uint8_t none[4] = {};
        load(view_mask, none, sizeof none);
        try {
            make_view_pipeline();
            can_view = true;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "The 3D view stays as it is: %s\n", e.what());
        }
    }

    void make_view_pipeline() {
        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
        sampling.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampling.maxLod = VK_LOD_CLAMP_NONE;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        if (smooth_ground) {
            VkPhysicalDeviceProperties about;
            GetPhysicalDeviceProperties(card, &about);
            sampling.anisotropyEnable = VK_TRUE;
            sampling.maxAnisotropy = std::min(8.0f, about.limits.maxSamplerAnisotropy);
        }
        check(CreateSampler(device, &sampling, nullptr, &repeating), "vkCreateSampler");
        sampling.anisotropyEnable = VK_FALSE;
        sampling.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(CreateSampler(device, &sampling, nullptr, &sky_sampler), "vkCreateSampler");

        VkDescriptorSetLayoutBinding binding{};
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        set.bindingCount = 1;
        set.pBindings = &binding;
        check(CreateDescriptorSetLayout(device, &set, nullptr, &one_texture), "vkCreateDescriptorSetLayout");
        VkPipelineLayoutCreateInfo layouts{};
        layouts.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layouts.setLayoutCount = 1;
        layouts.pSetLayouts = &one_texture;
        const VkPushConstantRange shift{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 3 * sizeof(float)};
        layouts.pushConstantRangeCount = 1;
        layouts.pPushConstantRanges = &shift;
        check(CreatePipelineLayout(device, &layouts, nullptr, &view_layout), "vkCreatePipelineLayout");
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, most_view_textures};
        VkDescriptorPoolCreateInfo sets{};
        sets.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        sets.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        sets.maxSets = most_view_textures;
        sets.poolSizeCount = 1;
        sets.pPoolSizes = &size;
        check(CreateDescriptorPool(device, &sets, nullptr, &view_descriptors), "vkCreateDescriptorPool");

        // Several samples for each pixel, the distance, and the finished picture.
        VkAttachmentDescription pictures[3]{};
        for (auto& picture : pictures) {
            picture.format = view_format;
            picture.samples = view_samples;
            picture.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            picture.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            picture.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            picture.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            picture.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            picture.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        pictures[1].format = depth_format;
        pictures[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        pictures[2].samples = VK_SAMPLE_COUNT_1_BIT;
        pictures[2].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        pictures[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        pictures[2].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        const VkAttachmentReference colour{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, distance{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
            finished{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription drawing{};
        drawing.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        drawing.colorAttachmentCount = 1;
        drawing.pColorAttachments = &colour;
        drawing.pResolveAttachments = &finished;
        drawing.pDepthStencilAttachment = &distance;
        constexpr VkPipelineStageFlags depth_stages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        VkSubpassDependency order[2]{};
        order[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        order[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_stages;
        order[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        order[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_stages;
        order[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
        order[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        order[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        order[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        order[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        order[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        info.attachmentCount = 3;
        info.pAttachments = pictures;
        info.subpassCount = 1;
        info.pSubpasses = &drawing;
        info.dependencyCount = 2;
        info.pDependencies = order;
        check(CreateRenderPass(device, &info, nullptr, &view_pass), "vkCreateRenderPass");

        const auto corners = make_shader(scene_corners_shader), colours = make_shader(scene_shader);
        const VkVertexInputBindingDescription each{0, sizeof(ViewCorner), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription parts[] = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(ViewCorner, position)},
                                                           {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ViewCorner, at)},
                                                           {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(ViewCorner, light)}};
        VkPipelineVertexInputStateCreateInfo input{};
        input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        input.vertexBindingDescriptionCount = 1;
        input.pVertexBindingDescriptions = &each;
        input.vertexAttributeDescriptionCount = 3;
        input.pVertexAttributeDescriptions = parts;
        view_pipeline = make_pipeline(corners, colours, view_pass, view_layout, &input);
        DestroyShaderModule(device, corners, nullptr);
        DestroyShaderModule(device, colours, nullptr);
    }

    // The graphics card must not draw any more.
    void close_view() {
        for (auto& [checksum, texture] : view_textures) destroy(texture.art);
        view_textures.clear();
        for (auto* texture : {&view_samples_art, &view_depth, &view_art, &view_mask}) destroy(*texture);
        if (view_pipeline) DestroyPipeline(device, view_pipeline, nullptr);
        if (view_pass) DestroyRenderPass(device, view_pass, nullptr);
        if (view_layout) DestroyPipelineLayout(device, view_layout, nullptr);
        if (view_descriptors) DestroyDescriptorPool(device, view_descriptors, nullptr);
        if (one_texture) DestroyDescriptorSetLayout(device, one_texture, nullptr);
        for (const auto one : {repeating, sky_sampler})
            if (one) DestroySampler(device, one, nullptr);
    }

    // "numbers" are the picture without letters and buttons.
    void look_at_view(const std::uint8_t* numbers) {
        const bool same = view.scene == picture.scene.scene && view.left == picture.scene.left && view.top == picture.scene.top;
        view = picture.scene;
        if (!can_view || layout.filter != 0 || !view.scene) return;
        auto shows = scene::visible(view, numbers);
        if (shows != view_shows) view_shows = std::move(shows), new_mask = true;
        SceneArt::Palette palette;
        for (std::size_t i = 0; i < 256; ++i)
            for (std::size_t c = 0; c < 3; ++c) palette[i][c] = static_cast<float>(picture.palette[i * 3 + c]) / 63;
        if (!same || palette != view_palette) new_view = true;
        view_palette = palette;
    }

    void load_levels(ViewTexture& to, const SceneArt::Levels& levels, bool sky) {
        auto art = make(levels.width, levels.height, VK_FORMAT_R8G8B8A8_UNORM, false, static_cast<std::uint32_t>(levels.sizes.size()));
        std::size_t bytes = 0;
        for (const auto& size : levels.sizes) bytes += size.size();
        try {
            need_buffer(large_upload, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
            if (!to.set) {
                VkDescriptorSetAllocateInfo set{};
                set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
                set.descriptorPool = view_descriptors;
                set.descriptorSetCount = 1;
                set.pSetLayouts = &one_texture;
                check(AllocateDescriptorSets(device, &set, &to.set), "vkAllocateDescriptorSets");
            }
        } catch (...) {
            destroy(art);
            throw;
        }
        std::vector<VkBufferImageCopy> regions;
        std::size_t offset = 0;
        std::uint32_t width = static_cast<std::uint32_t>(levels.width), height = static_cast<std::uint32_t>(levels.height);
        for (const auto& size : levels.sizes) {
            std::memcpy(large_upload.bytes + offset, size.data(), size.size());
            VkBufferImageCopy region{};
            region.bufferOffset = offset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<std::uint32_t>(regions.size()), 0, 1};
            region.imageExtent = {width, height, 1};
            regions.push_back(region);
            offset += size.size();
            width = std::max(width / 2, 1u), height = std::max(height / 2, 1u);
        }
        at_once([&](VkCommandBuffer buffer) {
            move(buffer, art, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            CmdCopyBufferToImage(buffer, large_upload.buffer, art.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<std::uint32_t>(regions.size()), regions.data());
            move(buffer, art, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        });
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle"); // the other frame may use the old one
        destroy(to.art);
        view_bytes += bytes - to.bytes;
        to.art = art, to.bytes = bytes;
        const VkDescriptorImageInfo image{sky ? sky_sampler : repeating, art.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = to.set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        UpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    // The light that leads from some colours to those of now, for each of red, green and blue. False when they are too different.
    template <class Colours>
    static bool fit(const Colours& colours, std::array<float, 3>& light) {
        std::array<float, 3> both{}, own{};
        colours([&](const float* then, const float* now) {
            for (std::size_t c = 0; c < 3; ++c) both[c] += then[c] * now[c], own[c] += then[c] * then[c];
        });
        for (std::size_t c = 0; c < 3; ++c) light[c] = own[c] > 0 ? both[c] / own[c] : 1;
        bool good = true;
        colours([&](const float* then, const float* now) {
            for (std::size_t c = 0; c < 3; ++c) good &= std::fabs(then[c] * light[c] - now[c]) < 0.03f;
        });
        for (const float l : light) good &= l < 1.02f; // made for a darker palette it would have too few shades
        return good;
    }

    // Those that only rays meet get their large ones later, one by one, so that the view need not wait.
    const ViewTexture* view_texture(const std::shared_ptr<const SceneTexture>& from, bool sky, bool in_view = true) {
        auto& texture = view_textures[from->checksum];
        if (texture.last_use == view_number) return texture.art.image ? &texture : nullptr;
        texture.last_use = view_number;
        if (!texture.from) {
            texture.from = from;
            std::array<bool, 256> has{};
            for (const auto number : from->numbers) has[number] = true;
            for (std::size_t i = 1; i < has.size(); ++i)
                if (has[i]) texture.used.push_back(static_cast<std::uint8_t>(i));
            if (from->brighter)
                for (const auto number : from->brighter->numbers) texture.amounts[number] += number ? 1.0f : 0.0f;
        }
        if (!texture.ordered && (in_view || !scene_art->waiting())) {
            constexpr std::size_t largest = 32u << 20;
            scene_art->order(*from, view_bytes > most_view_bytes / 2 ? largest / 8 : largest);
            texture.ordered = true;
        }
        if (texture.look) {
            const auto& look = *texture.look;
            fit([&](const auto& each) {
                for (std::size_t i = 0; i < look.samples; ++i) {
                    const float then[] = {static_cast<float>(look.colours[i][0]) / 255, static_cast<float>(look.colours[i][1]) / 255, static_cast<float>(look.colours[i][2]) / 255};
                    each(then, view_palette[look.numbers[i]].data());
                }
            }, texture.light);
            for (auto& l : texture.light) l = std::min(l, 1.25f);
            if (from->brighter) // as much darker as all its pixels together
                for (std::size_t c = 0; c < 3; ++c) {
                    float before = 0, now = 0;
                    for (std::size_t i = 0; i < texture.amounts.size(); ++i)
                        before += texture.amounts[i] * view_palette[i][c], now += texture.amounts[i] * view_palette[from->darker[i]][c];
                    if (before > 0) texture.light[c] = std::min(texture.light[c] * now / before, 1.25f);
                }
            return &texture;
        }
        const bool same = texture.art.image && fit([&](const auto& each) {
            for (const auto number : texture.used) each(texture.made_for[number].data(), view_palette[number].data());
        }, texture.light);
        if (same) return &texture;
        load_levels(texture, SceneArt::plain(*from, view_palette), sky);
        texture.made_for = view_palette;
        texture.light = {1, 1, 1};
        return &texture;
    }

    // Gives back what was not in the view for the longest time.
    void drop_view_textures() {
        if (view_bytes < most_view_bytes && view_textures.size() < most_view_textures * 3 / 4) return;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> oldest;
        for (const auto& [checksum, texture] : view_textures)
            if (texture.last_use + 100 < view_number) oldest.emplace_back(texture.last_use, checksum);
        if (oldest.empty()) return;
        std::sort(oldest.begin(), oldest.end());
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        for (std::size_t i = 0; i < (oldest.size() + 1) / 2; ++i) {
            auto& texture = view_textures[oldest[i].second];
            if (texture.set) FreeDescriptorSets(device, view_descriptors, 1, &texture.set);
            view_bytes -= texture.bytes;
            destroy(texture.art);
            view_textures.erase(oldest[i].second);
        }
    }

    // Loads the textures and makes the corners. Comes before the frame is started.
    void prepare_view() {
        if (!can_view || layout.filter != 0 || !view.scene || !layout.width) return;
        try {
            std::uint64_t checksum = 0;
            SceneArt::Levels levels;
            if (scene_art->take(checksum, levels) && levels.width) {
                const auto texture = view_textures.find(checksum);
                if (texture != view_textures.end()) {
                    load_levels(texture->second, levels, view.scene->sky && view.scene->sky->checksum == checksum);
                    texture->second.look = scene_art->find(*texture->second.from);
                    new_view = true;
                }
            }
            // Its pixels are those of the window.
            const auto& scene = *view.scene;
            const float across = static_cast<float>(layout.width) / static_cast<float>(Scenery::game_width), down = static_cast<float>(layout.height) / static_cast<float>(Scenery::game_height);
            float left = static_cast<float>(layout.wing) + static_cast<float>(view.left) * across, top = static_cast<float>(view.top) * down;
            float right = left + static_cast<float>(scene.width) * across, bottom = top + static_cast<float>(scene.height) * down;
            float aspect = static_cast<float>(scene.width) / static_cast<float>(scene.height); // of what belongs there
            if (layout.full) {
                left = top = 0, right = static_cast<float>(std::max(layout.window_width, 1)), bottom = static_cast<float>(std::max(layout.window_height, 1));
                aspect = right / bottom;
            } else if (wide()) {
                const auto more = static_cast<float>(layout.wing);
                left -= more, right += more;
                aspect *= (right - left) / (right - left - 2 * more);
            }
            const int box[] = {static_cast<int>(left), static_cast<int>(top), static_cast<int>(std::ceil(right)), static_cast<int>(std::ceil(bottom))};
            const std::int32_t now[] = {box[0], box[1], box[2] - box[0], box[3] - box[1]};
            if (!std::equal(std::begin(now), std::end(now), view_box)) std::copy(std::begin(now), std::end(now), view_box), new_view = true;
            if (need(view_mask, Scenery::game_width, Scenery::game_height, VK_FORMAT_R8_UNORM)) new_mask = true;
            if (enlarger && enlarger_state == enlarging::State::failed) {
                check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
                enlarger.reset();
                destroy(enlarged);
            }
            const bool smaller = enlarging();
            const float ratio = smaller ? Enlarger::ratio(layout.enlarging.mode) : 1;
            const auto drawn = [&](int size) { return std::max(static_cast<int>(std::lround(static_cast<float>(size) / ratio)), 1); };
            if (!view_art.target || view_art.width != drawn(now[2]) || view_art.height != drawn(now[3])) make_view_targets(drawn(now[2]), drawn(now[3]));
            if (!new_view) return;
            ++view_number;
            drop_view_textures();
            view_corners.clear();
            view_runs.clear();
            const float width = static_cast<float>(now[2]), height = static_cast<float>(now[3]);
            const float wide_as = static_cast<float>(scene.width), high_as = static_cast<float>(scene.height);
            // How much of the view it takes across. When the camera has not followed yet, that differs from 1.
            const float spread = scene.aspect / aspect;
            const auto add = [&](float x, float y, float w, float u, float v, const std::array<float, 3>& light) {
                x = (x / wide_as - 0.5f) * spread + 0.5f;
                x = (left - static_cast<float>(now[0]) + x * (right - left)) * 2 / width - 1;
                y = (top - static_cast<float>(now[1]) + y / high_as * (bottom - top)) * 2 / height - 1;
                constexpr float nearest = 0.05f; // nothing of the game comes that close
                view_corners.push_back({{x * w, y * w, nearest, w}, {u, v}, {light[0], light[1], light[2]}});
            };
            static const auto white = [] {
                auto one = std::make_shared<SceneTexture>();
                one->width = one->height = 1, one->numbers = {1};
                return one;
            }();
            if (scene.sky) {
                const auto* texture = view_texture(scene.sky, true);
                const float sky_width = static_cast<float>(scene.sky->width), sky_height = static_cast<float>(scene.sky->height);
                const float bottom = static_cast<float>(std::clamp(scene.sky->height - scene.sky_y, 0, scene.height));
                // The game does not make the sky narrower with the rest. It has
                // the same middle, and more on both sides.
                const float left = wide_as / 2 - wide_as / 2 / spread, right = wide_as / 2 + wide_as / 2 / spread;
                const auto across_sky = [&](float x) { return wide_as / 2 + (x - wide_as / 2) * scene.aspect * high_as / wide_as; };
                constexpr float far = 1e6f;
                for (const auto& [x, y] : {std::pair{left, 0.0f}, {right, 0.0f}, {left, bottom}, {right, 0.0f}, {left, bottom}, {right, bottom}})
                    add(x, y, far, (across_sky(x) + static_cast<float>(scene.sky_x)) / sky_width, (y + static_cast<float>(scene.sky_y)) / sky_height, texture->light);
                view_runs.push_back({texture, 0, 6});
                const float end = static_cast<float>(scene.height);
                for (const auto& [x, y] : {std::pair{left, bottom}, {right, bottom}, {left, end}, {right, bottom}, {left, end}, {right, end}}) add(x, y, far, 0, 0, view_palette[scene.below_sky]);
                view_runs.push_back({white_texture(white), 6, 6});
            }
            // How dark each row of the shades is.
            std::vector<std::array<float, 3>> shades(scene.shades.size() / 256);
            for (std::size_t row = 0; row < shades.size(); ++row) {
                std::array<float, 3> dark{}, whole{};
                for (std::size_t i = 1; i < 256; ++i)
                    for (std::size_t c = 0; c < 3; ++c) dark[c] += view_palette[scene.shades[row * 256 + i]][c], whole[c] += view_palette[i][c];
                for (std::size_t c = 0; c < 3; ++c) shades[row][c] = whole[c] > 0 ? dark[c] / whole[c] : 1;
            }
            for (const auto& run : scene.runs) {
                const ViewTexture* texture = run.texture ? view_texture(run.texture, false) : white_texture(white);
                const auto first = static_cast<std::uint32_t>(view_corners.size());
                for (auto i = run.first; i < run.first + run.count; ++i) {
                    const auto& corner = scene.corners[i];
                    auto light = texture->light;
                    if (!run.texture) light = view_palette[static_cast<std::size_t>(std::clamp(corner.u, 0.0f, 255.0f))];
                    else if (corner.light >= 0 && !shades.empty()) {
                        const auto& shade = shades[std::min(static_cast<std::size_t>(corner.light), shades.size() - 1)];
                        for (std::size_t c = 0; c < 3; ++c) light[c] *= shade[c];
                    }
                    add(corner.x, corner.y, corner.w, corner.u, corner.v, light);
                }
                view_runs.push_back({texture, first, run.count});
            }
            prepare_rays(aspect);
            prepare_enlarger();
            if (smaller && !(enlarging() && ray_view.world)) { // it stopped working just now
                if (enlarger) enlarger_state = enlarging::State::failed;
                new_view = true;
                prepare_view();
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "The 3D view goes back to the game's own: %s\n", e.what());
            can_view = false;
        }
    }
    const ViewTexture* white_texture(const std::shared_ptr<const SceneTexture>& white) {
        auto& texture = view_textures[white->checksum];
        texture.last_use = view_number;
        if (texture.art.image) return &texture;
        texture.from = white;
        load_levels(texture, {1, 1, {{255, 255, 255, 255}}}, false);
        return &texture;
    }

    void make_view_targets(int width, int height) {
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        for (auto* texture : {&view_samples_art, &view_depth, &view_art}) destroy(*texture);
        view_art = make(width, height, view_format, true);
        view_samples_art = make(width, height, view_format, true, 1, view_samples);
        view_depth = make(width, height, depth_format, true, 1, view_samples);
        const VkImageView views[] = {view_samples_art.view, view_depth.view, view_art.view};
        VkFramebufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        info.renderPass = view_pass;
        info.attachmentCount = 3;
        info.pAttachments = views;
        info.width = static_cast<std::uint32_t>(width);
        info.height = static_cast<std::uint32_t>(height);
        info.layers = 1;
        check(CreateFramebuffer(device, &info, nullptr, &view_art.target), "vkCreateFramebuffer");
        new_view = true;
    }

    void draw_view(Frame& frame) {
        if (!(new_view || make_sharper) || !view_shown() || view_corners.empty()) return;
        const bool small = enlarging() && ray_view.world;
        if (!new_view && !small) return;
        if (new_view && small) sharper_left = std::min(shifts(), 40), next_sharper = Clock::now() + std::chrono::milliseconds(70);
        new_view = false;
        const auto shift = small ? next_shift() : std::array<float, 2>{};
        const auto bytes = view_corners.size() * sizeof(ViewCorner);
        need_buffer(frame.corners, bytes + bytes / 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, bytes);
        std::memcpy(frame.corners.bytes, view_corners.data(), bytes);
        const VkClearValue empty[3]{}; // the distance is the other way round: 0 is the farthest
        VkRenderPassBeginInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = view_pass;
        info.framebuffer = view_art.target;
        info.renderArea.extent = {static_cast<std::uint32_t>(view_art.width), static_cast<std::uint32_t>(view_art.height)};
        info.clearValueCount = 3;
        info.pClearValues = empty;
        CmdBeginRenderPass(frame.buffer, &info, VK_SUBPASS_CONTENTS_INLINE);
        CmdBindPipeline(frame.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, view_pipeline);
        const VkViewport whole{0, 0, static_cast<float>(view_art.width), static_cast<float>(view_art.height), 0, 1};
        CmdSetViewport(frame.buffer, 0, 1, &whole);
        CmdSetScissor(frame.buffer, 0, 1, &info.renderArea);
        // Smaller pictures take textures as large as the full one, and more so because the shifts blur them.
        const float push[] = {2 * shift[0] / whole.width, 2 * shift[1] / whole.height, small ? -std::log2(Enlarger::ratio(layout.enlarging.mode)) - 1 : 0};
        CmdPushConstants(frame.buffer, view_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
        const VkDeviceSize start = 0;
        CmdBindVertexBuffers(frame.buffer, 0, 1, &frame.corners.buffer, &start);
        const ViewTexture* bound = nullptr;
        for (const auto& run : view_runs) {
            if (run.texture != bound) CmdBindDescriptorSets(frame.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, view_layout, 0, 1, &run.texture->set, 0, nullptr);
            bound = run.texture;
            CmdDraw(frame.buffer, run.count, 1, run.first, 0);
        }
        CmdEndRenderPass(frame.buffer);
        show_traced = ray_view.world != nullptr;
        if (!show_traced) return;
        try {
            const auto& wanted = layout.rays;
            rays->record(frame.buffer, next_frame, ray_view, {wanted.on && wanted.lights, wanted.on && wanted.mirrors, wanted.quality}, {small, shift[0], shift[1]});
            traced = view_art;
            traced.view = rays->finished().view;
        } catch (const std::exception& e) { // no memory, before the first command
            give_up_rays(e);
            view_went_wrong = small;
            return;
        }
        if (!small) return;
        try {
            draw_enlarged(frame.buffer, shift);
            traced = enlarged;
        } catch (const std::exception& e) {
            give_up_enlarger(e);
            view_went_wrong = true;
        }
    }

    // The window

    void destroy_screens() {
        for (auto& screen : screens) {
            DestroyFramebuffer(device, screen.target, nullptr);
            DestroyImageView(device, screen.view, nullptr);
            DestroySemaphore(device, screen.drawn, nullptr);
        }
        screens.clear();
    }

    // False when there is nothing to draw on, as in a minimized window.
    bool make_swapchain() {
        VkSurfaceCapabilitiesKHR can;
        check(GetPhysicalDeviceSurfaceCapabilitiesKHR(card, surface, &can), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        VkExtent2D size = can.currentExtent;
        if (size.width == UINT32_MAX) { // Wayland: the size is what we draw
            size.width = std::clamp(static_cast<std::uint32_t>(layout.window_width), can.minImageExtent.width, can.maxImageExtent.width);
            size.height = std::clamp(static_cast<std::uint32_t>(layout.window_height), can.minImageExtent.height, can.maxImageExtent.height);
        }
        if (!size.width || !size.height) return false;
        // Mailbox shows the newest picture and never waits for the monitor.
        std::uint32_t count = 0;
        check(GetPhysicalDeviceSurfacePresentModesKHR(card, surface, &count, nullptr), "vkGetPhysicalDeviceSurfacePresentModesKHR");
        std::vector<VkPresentModeKHR> modes(count);
        check(GetPhysicalDeviceSurfacePresentModesKHR(card, surface, &count, modes.data()), "vkGetPhysicalDeviceSurfacePresentModesKHR");
        const bool mailbox = std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end();
        VkSwapchainCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface = surface;
        info.minImageCount = std::max(can.minImageCount, mailbox ? 3u : 2u);
        if (can.maxImageCount) info.minImageCount = std::min(info.minImageCount, can.maxImageCount);
        info.imageFormat = format.format;
        info.imageColorSpace = format.colorSpace;
        info.imageExtent = size;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        info.preTransform = can.currentTransform;
        info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for (const auto alpha : {VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR})
            if (!(can.supportedCompositeAlpha & info.compositeAlpha)) info.compositeAlpha = alpha;
        info.presentMode = mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
        info.clipped = VK_TRUE;
        info.oldSwapchain = swapchain;
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        destroy_screens();
        VkSwapchainKHR made = VK_NULL_HANDLE;
        const auto result = CreateSwapchainKHR(device, &info, nullptr, &made);
        if (swapchain) DestroySwapchainKHR(device, swapchain, nullptr);
        swapchain = made;
        check(result, "vkCreateSwapchainKHR");
        extent = size;
        made_for_width = layout.window_width, made_for_height = layout.window_height;
        check(GetSwapchainImagesKHR(device, swapchain, &count, nullptr), "vkGetSwapchainImagesKHR");
        std::vector<VkImage> images(count);
        check(GetSwapchainImagesKHR(device, swapchain, &count, images.data()), "vkGetSwapchainImagesKHR");
        for (const auto image : images) {
            const auto view = make_view(image, format.format);
            screens.push_back({view, make_target(view, window_pass, size.width, size.height), make_semaphore()});
        }
        return true;
    }

    // Drawing

    // Finds out what the picture shows, and makes the layer for the shaders.
    void analyse() {
        found = false;
        layer_width = picture.width;
        const Scenery::Place place{layout.width, layout.height, layout.wing};
        const bool with_sprites = sprites && layout.filter == 0 && !picture.numbers.empty();
        if (sprites) {
            if (with_sprites) take_sprites();
            else show_sprites = false;
        }
        if (layout.wing && scenery && !picture.numbers.empty()) {
            const auto alone = [](int count, const std::function<void(int)>& work) {
                for (int i = 0; i < count; ++i) work(i);
            };
            scenery->look(with_sprites ? numbers.data() : picture.numbers.data(), picture.palette.data(), picture.pointer, place, alone, layer, with_sprites ? &sprites->busy() : nullptr);
            found = scenery->found();
        }
        look_at_view(with_sprites ? numbers.data() : picture.numbers.data());
        // Films have fewer pixels, so their wings are narrower too.
        if (found) layer_width += 2 * place.wing_units();
        else if (layout.wing) layer_width += 2 * ((layout.wing * picture.width + layout.width / 2) / layout.width);
        new_source = true;
    }

    // Takes the images with large ones out of the picture.
    void take_sprites() {
        numbers = picture.numbers;
        sprites->look(numbers, picture.palette.data(), picture.pointer, picture.drawn);
        show_sprites = sprites->any();
        const auto& changed = sprites->changed();
        stale_tiles.resize(changed.size());
        for (std::size_t i = 0; i < changed.size(); ++i) stale_tiles[i] |= changed[i], new_sprites |= changed[i] != 0;
        pixels = picture.pixels;
        const auto width = static_cast<std::size_t>(picture.width), height = static_cast<std::size_t>(picture.height), row = (width * 3 + 3) & ~std::size_t{3};
        for (std::size_t y = 0; y < height; ++y) {
            auto* to = &pixels[(height - 1 - y) * row];
            for (std::size_t x = 0; x < width; ++x)
                if (const auto number = numbers[y * width + x]; number != picture.numbers[y * width + x])
                    for (std::size_t c = 0; c < 3; ++c) to[x * 3 + c] = static_cast<std::uint8_t>(picture.palette[number * std::size_t{3} + 2 - c] * 255 / 63);
        }
    }
    std::vector<std::uint8_t> numbers, pixels; // of the picture without them, when it has any
    bool show_sprites = false;

    // Adds the changed tiles to the upload buffer, which must have room for them.
    std::vector<VkBufferImageCopy> write_sprites(Frame& frame, std::size_t offset) {
        constexpr std::size_t tile = SpriteLayer::tile * SpriteLayer::scale, across = SpriteLayer::tiles_across;
        std::vector<VkBufferImageCopy> regions;
        for (std::size_t at = 0; at < stale_tiles.size();) {
            if (!stale_tiles[at]) {
                ++at;
                continue;
            }
            const auto first = at, end = (at / across + 1) * across; // as many as there are next to each other
            while (at < end && stale_tiles[at]) stale_tiles[at++] = 0;
            const auto width = (at - first) * tile, x = first % across * tile, y = first / across * tile;
            VkBufferImageCopy region{};
            region.bufferOffset = offset;
            region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageOffset = {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), 0};
            region.imageExtent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(tile), 1};
            regions.push_back(region);
            for (std::size_t row = 0; row < tile; ++row, offset += width * 4)
                std::memcpy(frame.upload.bytes + offset, &sprites->pixels()[((y + row) * SpriteLayer::width + x) * 4], width * 4);
        }
        new_sprites = false;
        return regions;
    }
    std::size_t sprite_bytes() const {
        const auto count = static_cast<std::size_t>(std::count(stale_tiles.begin(), stale_tiles.end(), std::uint8_t{1}));
        return new_sprites ? count * SpriteLayer::tile * SpriteLayer::tile * SpriteLayer::scale * SpriteLayer::scale * 4 : 0;
    }

    // Fills the upload buffer of the frame with the layer, top row first.
    void write_source(Frame& frame) {
        const auto width = static_cast<std::size_t>(layer_width), height = static_cast<std::size_t>(picture.height);
        const auto row = [](std::size_t pixels) { return (pixels * 3 + 3) & ~std::size_t{3}; };
        const auto* visible = found ? scenery->layers().visible : nullptr;
        const std::size_t own = found ? width : static_cast<std::size_t>(picture.width), side = (width - own) / 2;
        const auto& from_pixels = found ? layer : show_sprites ? pixels : picture.pixels;
        std::vector<std::uint8_t> line(width * 4); // reading back from the buffer could be slow
        for (std::size_t i = 0; i < width; ++i) line[i * 4 + 3] = 255;
        for (std::size_t y = 0; y < height; ++y) {
            const auto* from = &from_pixels[(height - 1 - y) * row(own)];
            auto* to = &line[side * 4];
            for (std::size_t x = 0; x < own; ++x) to[x * 4] = from[x * 3 + 2], to[x * 4 + 1] = from[x * 3 + 1], to[x * 4 + 2] = from[x * 3];
            if (visible)
                for (std::size_t x = 0; x < width; ++x) to[x * 4 + 3] = visible[y * width + x];
            std::memcpy(frame.upload.bytes + y * width * 4, line.data(), line.size());
        }
        if (!found) return;
        const auto layers = scenery->layers();
        std::vector<std::uint8_t> both(2 * Scenery::game_width * Scenery::game_height);
        for (std::size_t i = 0; i < both.size() / 2; ++i) both[i * 2] = layers.in_front[i], both[i * 2 + 1] = layers.shift ? layers.shift[i] : Scenery::no_shift;
        std::memcpy(frame.upload.bytes + width * height * 4, both.data(), both.size());
    }

    void write_settings(Frame& frame, const Loaded* const* art) {
        Settings s{};
        const int left = layout.left - layout.wing, whole = layout.width + 2 * layout.wing;
        const int picture_box[] = {left, layout.top, whole, layout.height};
        std::copy(std::begin(picture_box), std::end(picture_box), s.picture);
        if (panel_open) {
            const int box[] = {(static_cast<int>(extent.width) - panel.width) / 2, (static_cast<int>(extent.height) - panel.height) / 2, panel.width, panel.height};
            std::copy(std::begin(box), std::end(box), s.panel);
        }
        s.light = panel_open ? 1 / 3.0f : 1;
        s.filter = layout.filter;
        s.wing = layout.wing;
        s.sprites = show_sprites && sprite_art.width > 1;
        s.wing_units = (layer_width - picture.width) / 2;
        if (found) {
            const auto layers = scenery->layers();
            s.shows = scenery_shows | (art[1] ? front_shows : 0) | (art[2] ? film_shows : 0) | (layers.icons ? icons_show : 0);
            for (int i = 0; i < static_cast<int>(arts); ++i)
                if (art[i] && art[i]->team.image) s.shows |= behind_team << i;
            const auto put = [](const Scenery::Box& box, std::int32_t* to) { to[0] = box.left, to[1] = box.top, to[2] = box.right, to[3] = box.bottom; };
            put(layers.film_box, s.film_box);
            for (int i = 0; i < Scenery::icon_count; ++i) put(Scenery::icon_box(i), s.icon_boxes[i]);
            s.lit = static_cast<std::int32_t>(layers.lit);
            s.brightness = static_cast<float>(layers.brightness) / 256;
            for (std::size_t i = 0; i < 256; ++i)
                for (std::size_t c = 0; c < 3; ++c) s.team[i][c] = static_cast<float>((*layers.team)[i][c]) / 255;
        }
        if (view_shown()) std::copy(std::begin(view_box), std::end(view_box), s.view);
        s.pointer_by[2] = full();
        if (wide() && view_shown()) {
            const auto across = [&](int x) { return layout.wing + x * layout.width / Scenery::game_width; };
            const auto down = [&](int y) { return y * layout.height / Scenery::game_height; };
            const int spread[] = {view_box[0] + layout.wing, view_box[0] + view_box[2] - layout.wing, down(wide_top), down(wide_bottom)};
            std::copy(std::begin(spread), std::end(spread), s.spread);
            if (layout.pointer_right || layout.pointer_down) {
                const auto box = Scenery::pointer_box(picture.pointer.x, picture.pointer.y);
                const int from[] = {across(box.left), down(box.top), across(box.right), down(box.bottom)};
                std::copy(std::begin(from), std::end(from), s.pointer);
                s.pointer_by[0] = layout.pointer_right, s.pointer_by[1] = layout.pointer_down;
            }
        }
        if (bar_shown && view.scene) {
            const int box[] = {bar_left, bar_top, bar.width, bar.height};
            std::copy(std::begin(box), std::end(box), s.bar);
        }
        std::memcpy(frame.settings.bytes, &s, sizeof s);
    }

    void write_set(const Frame& frame, const Loaded* const* art) {
        const VkDescriptorBufferInfo buffer{frame.settings.buffer, 0, sizeof(Settings)};
        std::array<VkDescriptorImageInfo, textures_in_set> images;
        std::array<VkWriteDescriptorSet, binding_count> writes{};
        std::size_t used = 0;
        const auto add = [&](const Texture& texture) {
            images[used++] = {sampler, texture.image ? texture.view : nothing.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        };
        const Texture* single[binding_count] = {nullptr, &source, &in_front, &smooth, &edges, &large, nullptr, nullptr, &icons, &panel, &sprite_art, show_traced ? &traced : &view_art, &view_mask, &bar};
        for (std::uint32_t i = 0; i < binding_count; ++i) {
            auto& write = writes[i];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = frame.set;
            write.dstBinding = i;
            write.descriptorCount = 1;
            write.descriptorType = i == settings_at ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            if (i == settings_at) {
                write.pBufferInfo = &buffer;
                continue;
            }
            write.pImageInfo = &images[used];
            if (single[i]) {
                add(*single[i]);
                continue;
            }
            write.descriptorCount = arts;
            for (std::uint32_t k = 0; k < arts; ++k) add(!art[k] ? nothing : i == art_at ? art[k]->colours : art[k]->team);
        }
        UpdateDescriptorSets(device, binding_count, writes.data(), 0, nullptr);
    }

    void draw_with(VkCommandBuffer buffer, VkPipeline pipeline, VkRenderPass pass, VkFramebuffer target, std::uint32_t width, std::uint32_t height) {
        VkRenderPassBeginInfo info{};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = pass;
        info.framebuffer = target;
        info.renderArea.extent = {width, height};
        CmdBeginRenderPass(buffer, &info, VK_SUBPASS_CONTENTS_INLINE);
        CmdBindPipeline(buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        const VkViewport view{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
        CmdSetViewport(buffer, 0, 1, &view);
        CmdSetScissor(buffer, 0, 1, &info.renderArea);
        const float size[] = {static_cast<float>(width), static_cast<float>(height)};
        CmdPushConstants(buffer, pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof size, size);
        CmdDraw(buffer, 3, 1, 0, 0);
        CmdEndRenderPass(buffer);
    }
    void draw_on(VkCommandBuffer buffer, VkPipeline pipeline, VkRenderPass pass, const Texture& target) {
        draw_with(buffer, pipeline, pass, target.target, static_cast<std::uint32_t>(target.width), static_cast<std::uint32_t>(target.height));
    }

    // Prepares what a frame needs apart from the window. Must come before the
    // frame is started, because loading waits for the graphics card.
    std::array<const Loaded*, arts> prepare() {
        std::array<const Loaded*, arts> art{};
        drop_unused();
        if (found) {
            const auto layers = scenery->layers();
            loaded.reserve(loaded.size() + arts); // the pointers must stay valid
            art = {find(layers.behind), find(layers.front), find(layers.film)};
        }
        if (picture.width && new_source) {
            need(source, layer_width, picture.height, VK_FORMAT_R8G8B8A8_UNORM);
            if (found) need(in_front, Scenery::game_width, Scenery::game_height, VK_FORMAT_R8G8_UNORM);
            need_target(smooth, layer_width, picture.height, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
            need_target(edges, layer_width, picture.height, VK_FORMAT_R16G16B16A16_SFLOAT, edges_pass);
            enlarge = true;
        }
        if (new_sprites && need(sprite_art, SpriteLayer::width, SpriteLayer::height, VK_FORMAT_R8G8B8A8_UNORM)) {
            std::fill(stale_tiles.begin(), stale_tiles.end(), std::uint8_t{1});
            sprite_art_empty = true;
        }
        const int width = std::max(layout.width + 2 * layout.wing, 1), height = std::max(layout.height, 1);
        if (picture.width && layout.filter == 0 && (large.width != width || large.height != height)) {
            need_target(large, width, height, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
            enlarge = true;
        }
        prepare_view();
        return art;
    }

    bool sprite_art_empty = true; // its layout is not known yet

    // False when the window has changed and this must be done again.
    bool draw() {
        const bool fits = swapchain && made_for_width == layout.window_width && made_for_height == layout.window_height;
        if (!fits && !make_swapchain()) return true;
        const auto art = prepare();
        auto& frame = frames[next_frame];
        wait(frame);
        std::uint32_t image = 0;
        // A hidden window may never get one.
        const auto got = AcquireNextImageKHR(device, swapchain, 100'000'000, frame.ready, VK_NULL_HANDLE, &image);
        if (got == VK_TIMEOUT || got == VK_NOT_READY) return false;
        if (got == VK_ERROR_OUT_OF_DATE_KHR) {
            make_swapchain();
            return false;
        }
        check(got, "vkAcquireNextImageKHR");

        begin(frame.buffer);
        const std::size_t source_bytes = picture.width && new_source
            ? static_cast<std::size_t>(layer_width) * static_cast<std::size_t>(picture.height) * 4 + 2 * Scenery::game_width * Scenery::game_height : 0;
        const auto mask_at = source_bytes + sprite_bytes();
        if (const auto size = mask_at + (new_mask ? view_shows.size() : 0)) need_buffer(frame.upload, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        if (new_sprites) {
            const auto regions = write_sprites(frame, source_bytes);
            move(frame.buffer, sprite_art, sprite_art_empty ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            CmdCopyBufferToImage(frame.buffer, frame.upload.buffer, sprite_art.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<std::uint32_t>(regions.size()), regions.data());
            move(frame.buffer, sprite_art, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            sprite_art_empty = false;
        }
        if (source_bytes) {
            write_source(frame);
            copy(frame.buffer, frame.upload, 0, source);
            if (found) copy(frame.buffer, frame.upload, static_cast<VkDeviceSize>(layer_width) * static_cast<VkDeviceSize>(picture.height) * 4, in_front);
            new_source = false;
        }
        if (new_mask) {
            std::memcpy(frame.upload.bytes + mask_at, view_shows.data(), view_shows.size());
            copy(frame.buffer, frame.upload, mask_at, view_mask);
            new_mask = false;
        }
        draw_view(frame);
        write_settings(frame, art.data());
        write_set(frame, art.data());
        CmdBindDescriptorSets(frame.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &frame.set, 0, nullptr);
        if (enlarge && layout.filter == 0 && !full()) {
            draw_on(frame.buffer, smooth_pipeline, colour_pass, smooth);
            draw_on(frame.buffer, edges_pipeline, edges_pass, edges);
            draw_on(frame.buffer, enlarge_pipeline, colour_pass, large);
            enlarge = false;
        }
        draw_with(frame.buffer, finish_pipeline, window_pass, screens[image].target, extent.width, extent.height);
        check(EndCommandBuffer(frame.buffer), "vkEndCommandBuffer");

        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{};
        submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.waitSemaphoreCount = submit.commandBufferCount = submit.signalSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.ready;
        submit.pWaitDstStageMask = &stage;
        submit.pCommandBuffers = &frame.buffer;
        submit.pSignalSemaphores = &screens[image].drawn;
        check(ResetFences(device, 1, &frame.done), "vkResetFences");
        check(QueueSubmit(queue, 1, &submit, frame.done), "vkQueueSubmit");
        next_frame = (next_frame + 1) % frames.size();
        VkPresentInfoKHR present{};
        present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
        present.waitSemaphoreCount = present.swapchainCount = 1;
        present.pWaitSemaphores = &screens[image].drawn;
        present.pSwapchains = &swapchain;
        present.pImageIndices = &image;
        const auto shown = QueuePresentKHR(queue, &present);
        if (shown == VK_ERROR_OUT_OF_DATE_KHR) {
            make_swapchain();
            return false;
        }
        check(shown, "vkQueuePresentKHR");
        return true;
    }

    void run() {
        bool again = false;
        for (;;) {
            bool look = false, load_panel = false, load_bar = false;
            Panel next_panel, next_bar;
            {
                std::unique_lock lock(mutex);
                const auto ready = [&] { return stopping || repaint || again; };
                const bool sharper = sharper_left > 0 && view_shown() && enlarging();
                if (art_is_coming()) changed.wait_for(lock, std::chrono::milliseconds(10), ready);
                else if (sharper) changed.wait_until(lock, next_sharper, ready);
                else changed.wait(lock, ready);
                make_sharper = sharper && Clock::now() >= next_sharper;
                if (make_sharper) --sharper_left, next_sharper = Clock::now() + std::chrono::milliseconds(12);
                if (stopping) return;
                repaint = false;
                if (has_picture) std::swap(picture, waiting), has_picture = false, look = true;
                if (!(layout.rays == waiting_layout.rays && layout.enlarging == waiting_layout.enlarging)) new_view = true;
                if (!(layout == waiting_layout)) layout = waiting_layout, look = true;
                if (has_panel) next_panel = std::move(waiting_panel), has_panel = false, load_panel = true;
                if (has_bar) next_bar = std::move(waiting_bar), bar_left = waiting_bar_left, bar_top = waiting_bar_top, has_bar = false, load_bar = true;
            }
            const auto load_pixels = [&](Texture& texture, const Panel& from) {
                std::vector<std::uint8_t> bytes;
                bytes.reserve(from.pixels.size() * 4);
                for (const auto p : from.pixels)
                    for (const int shift : {16, 8, 0, 24}) bytes.push_back(static_cast<std::uint8_t>(p >> shift));
                need(texture, from.width, from.height, VK_FORMAT_R8G8B8A8_UNORM);
                load(texture, bytes.data(), bytes.size());
            };
            if (load_panel && (panel_open = !next_panel.pixels.empty())) load_pixels(panel, next_panel);
            if (load_bar && (bar_shown = !next_bar.pixels.empty())) load_pixels(bar, next_bar);
            if (look && picture.width) analyse();
            again = !draw();
            if (view_went_wrong) view_went_wrong = false, new_view = again = true;
        }
    }

    void start() {
        thread = std::thread([this] {
            try {
                run();
            } catch (const std::exception& e) {
                std::fprintf(stderr, "Vulkan stopped working: %s\n", e.what());
                failed = true;
            }
            const std::lock_guard lock(mutex);
            has_ended = true;
            ended.notify_all();
        });
    }

    // Whether the thread has ended. A driver can hold it while the window is hidden.
    bool stop() {
        if (!thread.joinable()) return true;
        std::unique_lock lock(mutex);
        stopping = true;
        changed.notify_all();
        if (!ended.wait_for(lock, std::chrono::seconds(1), [&] { return has_ended; })) {
            thread.detach();
            return false;
        }
        lock.unlock();
        thread.join();
        return true;
    }

    // Everything the graphics card gave, also after a failure half way.
    void release() {
        if (device && DestroyDevice) {
            if (DeviceWaitIdle) DeviceWaitIdle(device);
            destroy_everything();
            DestroyDevice(device, nullptr);
        }
        if (surface && DestroySurfaceKHR) DestroySurfaceKHR(instance, surface, nullptr);
        if (instance && DestroyInstance) DestroyInstance(instance, nullptr);
    }
    void destroy_everything() {
        if (!DestroySemaphore) return; // the last one: not all functions were found
        if (shaders) DestroyPipelineCache(device, shaders, nullptr);
        destroy_screens();
        if (swapchain) DestroySwapchainKHR(device, swapchain, nullptr);
        enlarger.reset();
        destroy(enlarged);
        rays.reset();
        close_view();
        for (auto* texture : {&source, &in_front, &smooth, &edges, &large, &icons, &panel, &sprite_art, &bar, &nothing}) destroy(*texture);
        for (auto& l : loaded) destroy(l.colours), destroy(l.team);
        for (auto& texture : spare) destroy(texture);
        destroy(large_upload);
        for (auto& frame : frames) {
            destroy(frame.settings);
            destroy(frame.upload);
            destroy(frame.corners);
            if (frame.done) DestroyFence(device, frame.done, nullptr);
            if (frame.ready) DestroySemaphore(device, frame.ready, nullptr);
        }
        for (const auto pipeline : {smooth_pipeline, edges_pipeline, enlarge_pipeline, finish_pipeline})
            if (pipeline) DestroyPipeline(device, pipeline, nullptr);
        for (const auto pass : {edges_pass, colour_pass, window_pass})
            if (pass) DestroyRenderPass(device, pass, nullptr);
        if (commands) DestroyCommandPool(device, commands, nullptr);
        if (descriptors) DestroyDescriptorPool(device, descriptors, nullptr);
        if (pipeline_layout) DestroyPipelineLayout(device, pipeline_layout, nullptr);
        if (set_layout) DestroyDescriptorSetLayout(device, set_layout, nullptr);
        if (sampler) DestroySampler(device, sampler, nullptr);
    }

    template <class Change>
    void hand_over(const Change& change) {
        {
            const std::lock_guard lock(mutex);
            change();
            repaint = true;
        }
        changed.notify_all();
    }
};

Gpu::Gpu(const System& system, std::shared_ptr<Scenery> scenery, std::shared_ptr<SpriteArt> sprites, bool slow) {
    auto work = std::make_unique<Work>();
    work->scenery = scenery;
    work->scene_art = std::make_unique<SceneArt>(sprites);
    if (sprites) work->sprites = std::make_unique<SpriteLayer>(std::move(sprites));
    work->open(system, slow);
    if (scenery) scenery->leave_unscaled();
    work_ = work.release();
    work_->start();
}

Gpu::~Gpu() {
    if (work_->stop()) delete work_;
}

const std::string& Gpu::name() const { return work_->name; }
bool Gpu::failed() const { return work_->failed; }
bool Gpu::can_trace() const { return work_->can_view && work_->can_trace; }
enlarging::Found Gpu::enlarger() const {
    if (!work_->can_view) return {};
    const std::lock_guard lock(work_->enlarger_texts);
    return {work_->enlarger_kind, work_->enlarger_state, work_->enlarger_name, work_->enlarger_why, work_->without_dlss};
}
void Gpu::repaint() {
    work_->hand_over([] {});
}

void Gpu::arrange(const Layout& layout) {
    if (layout == work_->waiting_layout) return; // only this thread changes it
    work_->hand_over([&] { work_->waiting_layout = layout; });
}

void Gpu::show(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette,
               const Scenery::Pointer& pointer, std::shared_ptr<const std::vector<DrawnSprite>> drawn) {
    if (width < 1 || height < 1) return;
    auto& last = work_->last;
    const auto size = static_cast<std::size_t>((width * 3 + 3) & ~3) * static_cast<std::size_t>(height);
    const auto &a = pointer, &b = last.pointer;
    if (last.width == width && last.height == height && last.numbers.empty() == !numbers && a.x == b.x && a.y == b.y && a.right == b.right &&
        a.down == b.down && std::equal(last.pixels.begin(), last.pixels.end(), pixels))
        return;
    last.width = width, last.height = height, last.pointer = pointer;
    last.pixels.assign(pixels, pixels + size);
    last.numbers.clear();
    last.palette.clear();
    last.drawn = std::move(drawn);
    if (numbers) {
        last.numbers.assign(numbers, numbers + width * height);
        last.palette.assign(palette, palette + 768);
    }
    auto scene = numbers && width == Scenery::game_width && height == Scenery::game_height ? scene::find(numbers) : ShownScene{};
    work_->track_same = scene.scene ? scene.same : 0;
    // A view that fills the window stays until track::update gives it up.
    if (scene.scene || !work_->waiting_layout.full) last.scene = std::move(scene);
    work_->hand_over([this] {
        work_->waiting = work_->last;
        work_->has_picture = true;
    });
}

void Gpu::show_panel(const std::uint32_t* pixels, int width, int height) {
    work_->hand_over([&] {
        auto& panel = work_->waiting_panel;
        panel = {};
        if (pixels) panel.pixels.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        panel.width = width, panel.height = height;
        work_->has_panel = true;
    });
}

Gpu::Track Gpu::track() const {
    const auto& last = work_->last;
    if (!work_->can_view || work_->failed || !last.scene.scene || work_->track_same <= 0) return {};
    return {true, last.scene.left, last.scene.top, last.scene.scene->width, last.scene.scene->height, work_->track_same};
}

void Gpu::show_bar(const std::uint32_t* pixels, int left, int top, int width, int height) {
    work_->hand_over([&] {
        auto& bar = work_->waiting_bar;
        bar = {};
        if (pixels) bar.pixels.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        bar.width = width, bar.height = height;
        work_->waiting_bar_left = left, work_->waiting_bar_top = top;
        work_->has_bar = true;
    });
}
