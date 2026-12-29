#include "gpu.hpp"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace {
#include "shaders/spirv.inc"

#define INSTANCE_FUNCTIONS(each)                                                                                                       \
    each(DestroyInstance) each(EnumeratePhysicalDevices) each(GetPhysicalDeviceProperties) each(GetPhysicalDeviceMemoryProperties)     \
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
    each(CmdSetScissor) each(CmdDraw) each(CreateFence) each(DestroyFence) each(WaitForFences) each(ResetFences)                       \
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
};
enum Shows { scenery_shows = 1, front_shows = 2, film_shows = 4, icons_show = 8, behind_team = 16, front_team = 32, film_team = 64 };

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer target = VK_NULL_HANDLE; // of those that shaders draw
    VkFormat format = VK_FORMAT_UNDEFINED;
    int width = 0, height = 0;
};
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint8_t* bytes = nullptr;
    VkDeviceSize size = 0;
};

enum Binding { settings_at, source_at, in_front_at, smooth_at, edges_at, large_at, art_at, team_at, icons_at, panel_at, sprites_at, binding_count };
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
    };
    struct Panel {
        std::vector<std::uint32_t> pixels;
        int width = 0, height = 0;
    };
    std::mutex mutex;
    std::condition_variable changed, ended;
    Picture waiting;
    Panel waiting_panel;
    Layout waiting_layout;
    bool has_picture = false, has_panel = false, repaint = false, stopping = false, has_ended = false;
    std::atomic<bool> failed{false};

    Picture last; // of the game's thread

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
        Buffer settings, upload;
    };
    std::array<Frame, 2> frames;
    std::size_t next_frame = 0;

    Texture source, in_front, smooth, edges, large, icons, panel, sprite_art, nothing;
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
        about.apiVersion = VK_API_VERSION_1_0;
        std::vector<const char*> extensions;
        for (const auto& extension : system.extensions) extensions.push_back(extension.c_str());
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
        open_card();
        const auto known = open_shaders(system.shaders);
        make_passes_and_pipelines();
        keep_shaders(system.shaders, known);
        make_frames();
        for (auto* texture : {&source, &in_front, &icons, &panel, &sprite_art, &nothing}) *texture = make(1, 1, VK_FORMAT_R8G8B8A8_UNORM, false);
        const std::uint8_t black[4] = {};
        for (auto* texture : {&source, &in_front, &icons, &panel, &sprite_art, &nothing}) load(*texture, black, sizeof black);
        need_target(smooth, 1, 1, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
        need_target(edges, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, edges_pass);
        need_target(large, 1, 1, VK_FORMAT_A2B10G10R10_UNORM_PACK32, colour_pass);
        load_icons();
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

    void open_card() {
        GetPhysicalDeviceMemoryProperties(card, &memories);
        const float priority = 1;
        VkDeviceQueueCreateInfo queues{};
        queues.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queues.queueFamilyIndex = family;
        queues.queueCount = 1;
        queues.pQueuePriorities = &priority;
        const char* extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        VkDeviceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        info.queueCreateInfoCount = 1;
        info.pQueueCreateInfos = &queues;
        info.enabledExtensionCount = 1;
        info.ppEnabledExtensionNames = &extension;
        check(CreateDevice(card, &info, nullptr, &device), "vkCreateDevice");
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

    VkPipeline make_pipeline(VkShaderModule corners, VkShaderModule colours, VkRenderPass pass) {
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
        samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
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
        info.pVertexInputState = &input;
        info.pInputAssemblyState = &shape;
        info.pViewportState = &view;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &samples;
        info.pColorBlendState = &blend;
        info.pDynamicState = &dynamic;
        info.layout = pipeline_layout;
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
            const auto result = make_pipeline(corners, shader, pass);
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
    void need_buffer(Buffer& buffer, VkDeviceSize size, VkBufferUsageFlags use) {
        if (buffer.size >= size) return;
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

    VkImageView make_view(VkImage image, VkFormat of) {
        VkImageViewCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        info.image = image;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.format = of;
        info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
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

    Texture make(int width, int height, VkFormat of, bool drawn) {
        Texture texture;
        texture.format = of, texture.width = width, texture.height = height;
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = of;
        info.extent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | (drawn ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(CreateImage(device, &info, nullptr, &texture.image), "vkCreateImage");
        try {
            VkMemoryRequirements needs;
            GetImageMemoryRequirements(device, texture.image, &needs);
            texture.memory = allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
            check(BindImageMemory(device, texture.image, texture.memory, 0), "vkBindImageMemory");
            texture.view = make_view(texture.image, of);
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
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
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
        const Texture* single[binding_count] = {nullptr, &source, &in_front, &smooth, &edges, &large, nullptr, nullptr, &icons, &panel, &sprite_art};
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
        if (const auto size = source_bytes + sprite_bytes()) need_buffer(frame.upload, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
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
        write_settings(frame, art.data());
        write_set(frame, art.data());
        CmdBindDescriptorSets(frame.buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &frame.set, 0, nullptr);
        if (enlarge && layout.filter == 0) {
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
            bool look = false, load_panel = false;
            Panel next_panel;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return stopping || repaint || again; });
                if (stopping) return;
                repaint = false;
                if (has_picture) std::swap(picture, waiting), has_picture = false, look = true;
                if (!(layout == waiting_layout)) layout = waiting_layout, look = true;
                if (has_panel) next_panel = std::move(waiting_panel), has_panel = false, load_panel = true;
            }
            if (load_panel) {
                panel_open = !next_panel.pixels.empty();
                if (panel_open) {
                    std::vector<std::uint8_t> bytes;
                    bytes.reserve(next_panel.pixels.size() * 4);
                    for (const auto p : next_panel.pixels)
                        for (const int shift : {16, 8, 0, 24}) bytes.push_back(static_cast<std::uint8_t>(p >> shift));
                    need(panel, next_panel.width, next_panel.height, VK_FORMAT_R8G8B8A8_UNORM);
                    load(panel, bytes.data(), bytes.size());
                }
            }
            if (look && picture.width) analyse();
            again = !draw();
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
        for (auto* texture : {&source, &in_front, &smooth, &edges, &large, &icons, &panel, &sprite_art, &nothing}) destroy(*texture);
        for (auto& l : loaded) destroy(l.colours), destroy(l.team);
        for (auto& texture : spare) destroy(texture);
        destroy(large_upload);
        for (auto& frame : frames) {
            destroy(frame.settings);
            destroy(frame.upload);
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
