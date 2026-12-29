#include "rays.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace {
#include "shaders/rays.inc"

#define RAY_FUNCTIONS(each)                                                                                                            \
    each(DeviceWaitIdle) each(QueueSubmit) each(QueueWaitIdle) each(CreateImage) each(DestroyImage) each(CreateImageView)              \
    each(DestroyImageView) each(GetImageMemoryRequirements) each(GetBufferMemoryRequirements) each(AllocateMemory) each(FreeMemory)    \
    each(BindImageMemory) each(BindBufferMemory) each(MapMemory) each(CreateBuffer) each(DestroyBuffer) each(CreateSampler)            \
    each(DestroySampler) each(CreateShaderModule) each(DestroyShaderModule) each(CreateDescriptorSetLayout)                            \
    each(DestroyDescriptorSetLayout) each(CreateDescriptorPool) each(DestroyDescriptorPool) each(AllocateDescriptorSets)               \
    each(UpdateDescriptorSets) each(CreatePipelineLayout) each(DestroyPipelineLayout) each(CreateComputePipelines)                     \
    each(DestroyPipeline) each(CreateCommandPool) each(DestroyCommandPool) each(AllocateCommandBuffers) each(BeginCommandBuffer)       \
    each(EndCommandBuffer) each(CmdPipelineBarrier) each(CmdBindPipeline) each(CmdBindDescriptorSets) each(CmdPushConstants)           \
    each(CmdDispatch) each(GetBufferDeviceAddress) each(CreateAccelerationStructureKHR) each(DestroyAccelerationStructureKHR)          \
    each(GetAccelerationStructureBuildSizesKHR) each(CmdBuildAccelerationStructuresKHR) each(GetAccelerationStructureDeviceAddressKHR)

void check(VkResult result, const char* what) {
    if (result < 0) throw std::runtime_error(std::string(what) + " failed (" + std::to_string(result) + ")");
}

// The same as in rays.glsl, one after the other without gaps.
struct Settings {
    float camera[12];
    float lens[2], sky_at[2], sky_scale[2];
    float sun[3], sun_light;
    float sky_light[3], sun_size;
    float below_sky[3], wet;
    float sky_shade[3];
    std::int32_t sky;
    float time;
    std::int32_t shadow_rays, corner_rays, mirror_rays, divide, lights, mirrors, moves;
    float jitter[2], grain[2], sky_moved[2], lens_before[2], camera_before[12];
};
static_assert(sizeof(Settings) == 248);
struct Thing {
    std::uint32_t first_triangle, first_material;
    float before[12];
};
struct Material {
    float at[6], light[3];
    std::int32_t image;
    std::uint32_t kind;
};
struct Step {
    std::int32_t size, from_between;
};

enum Binding { settings_at, world_at, triangles_at, things_at, materials_at, view_at, seen_at, mirrored_at, light_at, light_between_at, finished_at, images_at, distances_at, motion_at, binding_count };

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint8_t* bytes = nullptr; // null when only the graphics card reaches it
    VkDeviceAddress address = 0;
    VkDeviceSize size = 0;
};
struct Sheet {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
};
}

struct Rays::Work {
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memories{};
    VkDeviceSize scratch_step = 256;
#define DECLARE(function) PFN_vk##function function = nullptr;
    RAY_FUNCTIONS(DECLARE)
#undef DECLARE

    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkDescriptorPool descriptors = VK_NULL_HANDLE;
    VkPipeline trace = VK_NULL_HANDLE, light = VK_NULL_HANDLE, smooth_light = VK_NULL_HANDLE, compose = VK_NULL_HANDLE;
    VkCommandPool commands = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;

    // The shapes of the circuit
    std::shared_ptr<const World::Shapes> shapes;
    Buffer triangles, built;
    std::vector<VkAccelerationStructureKHR> models;
    std::vector<VkDeviceAddress> addresses;

    struct Frame {
        VkDescriptorSet set = VK_NULL_HANDLE;
        Buffer settings, instances, things, materials, top_memory, scratch;
        VkAccelerationStructureKHR top = VK_NULL_HANDLE;
        std::uint32_t room = 0; // for things
    };
    std::array<Frame, frames> all;

    int width = 0, height = 0;
    VkImageView drawn = VK_NULL_HANDLE;
    Sheet seen, mirrored, lights, lights_between, finished, distances, motion;
    static constexpr std::size_t picture_count = 7;
    std::array<Sheet*, picture_count> pictures() { return {&seen, &mirrored, &lights, &lights_between, &finished, &distances, &motion}; }

    // The last view, when an enlarger wants to know what has moved since
    struct Before {
        bool known = false;
        float camera[12]{}, lens[2]{}, sky_at[2]{};
        std::shared_ptr<const World> world;
    } before, next;
    std::unordered_map<std::uint32_t, const float*> places_before; // of the things in that world
    bool cut = true;
    unsigned times = 0;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    float sky_at[2] = {0, 0.8f}, sky_scale[2] = {0.5f, 1}; // of the last view that showed the sky

    ~Work() { release(); }

    // Memory

    VkDeviceMemory allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags flags, bool with_address) {
        VkMemoryAllocateFlagsInfo use{};
        use.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
        use.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
        for (std::uint32_t i = 0; i < memories.memoryTypeCount; ++i) {
            if (!(needs.memoryTypeBits >> i & 1) || (memories.memoryTypes[i].propertyFlags & flags) != flags) continue;
            VkMemoryAllocateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
            info.pNext = with_address ? &use : nullptr;
            info.allocationSize = needs.size;
            info.memoryTypeIndex = i;
            VkDeviceMemory memory;
            if (AllocateMemory(device, &info, nullptr, &memory) == VK_SUCCESS) return memory;
        }
        throw std::runtime_error("the graphics card has no memory left for ray tracing");
    }

    // The old content is lost when it is too small. "shared" memory can be written from here.
    void need(Buffer& buffer, VkDeviceSize size, VkBufferUsageFlags use, bool shared) {
        size = std::max<VkDeviceSize>(size, 16);
        if (buffer.size >= size) return;
        destroy(buffer);
        VkBufferCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size = size;
        info.usage = use | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        check(CreateBuffer(device, &info, nullptr, &buffer.buffer), "vkCreateBuffer");
        VkMemoryRequirements needs;
        GetBufferMemoryRequirements(device, buffer.buffer, &needs);
        buffer.memory = allocate(needs, shared ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, true);
        check(BindBufferMemory(device, buffer.buffer, buffer.memory, 0), "vkBindBufferMemory");
        if (shared) {
            void* bytes = nullptr;
            check(MapMemory(device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &bytes), "vkMapMemory");
            buffer.bytes = static_cast<std::uint8_t*>(bytes);
        }
        VkBufferDeviceAddressInfo where{};
        where.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        where.buffer = buffer.buffer;
        buffer.address = GetBufferDeviceAddress(device, &where);
        buffer.size = size;
    }
    void destroy(Buffer& buffer) {
        if (buffer.buffer) DestroyBuffer(device, buffer.buffer, nullptr);
        if (buffer.memory) FreeMemory(device, buffer.memory, nullptr);
        buffer = {};
    }

    void make(Sheet& picture, int wide, int high, VkFormat format) {
        destroy(picture);
        picture.format = format;
        VkImageCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {static_cast<std::uint32_t>(wide), static_cast<std::uint32_t>(high), 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        check(CreateImage(device, &info, nullptr, &picture.image), "vkCreateImage");
        VkMemoryRequirements needs;
        GetImageMemoryRequirements(device, picture.image, &needs);
        picture.memory = allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
        check(BindImageMemory(device, picture.image, picture.memory, 0), "vkBindImageMemory");
        VkImageViewCreateInfo view{};
        view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view.image = picture.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(CreateImageView(device, &view, nullptr, &picture.view), "vkCreateImageView");
    }
    void destroy(Sheet& picture) {
        if (picture.view) DestroyImageView(device, picture.view, nullptr);
        if (picture.image) DestroyImage(device, picture.image, nullptr);
        if (picture.memory) FreeMemory(device, picture.memory, nullptr);
        picture = {};
    }

    // Setting up

    template <std::size_t size>
    VkPipeline make_pipeline(const std::uint32_t (&code)[size], VkPipelineCache shaders) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = sizeof code;
        info.pCode = code;
        VkShaderModule shader;
        check(CreateShaderModule(device, &info, nullptr, &shader), "vkCreateShaderModule");
        VkComputePipelineCreateInfo pipeline{};
        pipeline.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pipeline.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pipeline.stage.module = shader;
        pipeline.stage.pName = "main";
        pipeline.layout = layout;
        VkPipeline result = VK_NULL_HANDLE;
        const auto made = CreateComputePipelines(device, shaders, 1, &pipeline, nullptr, &result);
        DestroyShaderModule(device, shader, nullptr);
        check(made, "vkCreateComputePipelines");
        return result;
    }

    void open(const Card& card, std::uint32_t family, PFN_vkGetDeviceProcAddr get, VkPipelineCache shaders) {
#define LOAD(function)                                                                                 \
    function = reinterpret_cast<PFN_vk##function>(get(device, "vk" #function));                        \
    if (!function) throw std::runtime_error("the graphics driver has no vk" #function);
        RAY_FUNCTIONS(LOAD)
#undef LOAD
        reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(card.get(card.instance, "vkGetPhysicalDeviceMemoryProperties"))(card.card, &memories);
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{};
        limits.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR;
        VkPhysicalDeviceProperties2 about{};
        about.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        about.pNext = &limits;
        reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(card.get(card.instance, "vkGetPhysicalDeviceProperties2"))(card.card, &about);
        scratch_step = std::max<VkDeviceSize>(limits.minAccelerationStructureScratchOffsetAlignment, 1);

        VkSamplerCreateInfo sampling{};
        sampling.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        check(CreateSampler(device, &sampling, nullptr, &sampler), "vkCreateSampler");

        const auto type = [](std::uint32_t binding) {
            switch (binding) {
            case settings_at: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            case world_at: return VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
            case triangles_at: case things_at: case materials_at: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            case view_at: case images_at: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            default: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            }
        };
        VkDescriptorSetLayoutBinding bindings[binding_count]{};
        VkDescriptorBindingFlags flags[binding_count]{};
        flags[images_at] = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
        for (std::uint32_t i = 0; i < binding_count; ++i) bindings[i] = {i, type(i), i == images_at ? most_images : 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        VkDescriptorSetLayoutBindingFlagsCreateInfo some{};
        some.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
        some.bindingCount = binding_count;
        some.pBindingFlags = flags;
        VkDescriptorSetLayoutCreateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        set.pNext = &some;
        set.bindingCount = binding_count;
        set.pBindings = bindings;
        check(CreateDescriptorSetLayout(device, &set, nullptr, &set_layout), "vkCreateDescriptorSetLayout");
        const VkPushConstantRange step{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Step)};
        VkPipelineLayoutCreateInfo layouts{};
        layouts.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        layouts.setLayoutCount = layouts.pushConstantRangeCount = 1;
        layouts.pSetLayouts = &set_layout;
        layouts.pPushConstantRanges = &step;
        check(CreatePipelineLayout(device, &layouts, nullptr, &layout), "vkCreatePipelineLayout");

        constexpr auto count = static_cast<std::uint32_t>(frames);
        const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count}, {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, count},
                                              {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * count}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, picture_count * count},
                                              {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (most_images + 1) * count}};
        VkDescriptorPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pool.maxSets = count;
        pool.poolSizeCount = static_cast<std::uint32_t>(std::size(sizes));
        pool.pPoolSizes = sizes;
        check(CreateDescriptorPool(device, &pool, nullptr, &descriptors), "vkCreateDescriptorPool");
        for (auto& frame : all) {
            VkDescriptorSetAllocateInfo one{};
            one.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
            one.descriptorPool = descriptors;
            one.descriptorSetCount = 1;
            one.pSetLayouts = &set_layout;
            check(AllocateDescriptorSets(device, &one, &frame.set), "vkAllocateDescriptorSets");
            need(frame.settings, sizeof(Settings), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true);
        }

        VkCommandPoolCreateInfo of{};
        of.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        of.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        of.queueFamilyIndex = family;
        check(CreateCommandPool(device, &of, nullptr, &commands), "vkCreateCommandPool");
        VkCommandBufferAllocateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        buffer.commandPool = commands;
        buffer.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        buffer.commandBufferCount = 1;
        check(AllocateCommandBuffers(device, &buffer, &command), "vkAllocateCommandBuffers");

        trace = make_pipeline(trace_shader, shaders);
        light = make_pipeline(light_shader, shaders);
        smooth_light = make_pipeline(smooth_light_shader, shaders);
        compose = make_pipeline(compose_shader, shaders);
    }

    // The graphics card must not draw any more. Also after a failure half way.
    void release() {
        if (!DestroyAccelerationStructureKHR) return; // the last function of all
        drop_shapes();
        for (auto& frame : all) {
            if (frame.top) DestroyAccelerationStructureKHR(device, frame.top, nullptr);
            for (auto* buffer : {&frame.settings, &frame.instances, &frame.things, &frame.materials, &frame.top_memory, &frame.scratch}) destroy(*buffer);
        }
        for (auto* picture : pictures()) destroy(*picture);
        for (const auto pipeline : {trace, light, smooth_light, compose})
            if (pipeline) DestroyPipeline(device, pipeline, nullptr);
        if (commands) DestroyCommandPool(device, commands, nullptr);
        if (descriptors) DestroyDescriptorPool(device, descriptors, nullptr);
        if (layout) DestroyPipelineLayout(device, layout, nullptr);
        if (set_layout) DestroyDescriptorSetLayout(device, set_layout, nullptr);
        if (sampler) DestroySampler(device, sampler, nullptr);
    }

    // The circuit

    void drop_shapes() {
        for (const auto model : models)
            if (model) DestroyAccelerationStructureKHR(device, model, nullptr);
        models.clear();
        addresses.clear();
        destroy(built);
        destroy(triangles);
        shapes = nullptr;
    }

    static constexpr VkDeviceSize up_to(VkDeviceSize size, VkDeviceSize step) { return (size + step - 1) / step * step; }

    VkAccelerationStructureKHR make_structure(const Buffer& memory, VkDeviceSize offset, VkDeviceSize size, VkAccelerationStructureTypeKHR type) {
        VkAccelerationStructureCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
        info.buffer = memory.buffer;
        info.offset = offset;
        info.size = size;
        info.type = type;
        VkAccelerationStructureKHR made;
        check(CreateAccelerationStructureKHR(device, &info, nullptr, &made), "vkCreateAccelerationStructureKHR");
        return made;
    }

    void load(const std::shared_ptr<const World::Shapes>& from) {
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        drop_shapes();
        const auto bytes = from->triangles.size() * sizeof(World::Triangle);
        need(triangles, bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        std::memcpy(triangles.bytes, from->triangles.data(), bytes);
        Buffer places, scratch;
        try {
            need(places, from->places.size() * sizeof from->places[0], VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true);
            std::memcpy(places.bytes, from->places.data(), from->places.size() * sizeof from->places[0]);
            const auto count = from->models.size();
            // Those with holes are a second part, because rays have to ask there whether they hit.
            struct Parts {
                VkAccelerationStructureGeometryKHR two[2];
                VkAccelerationStructureBuildRangeInfoKHR ranges[2];
                const VkAccelerationStructureBuildRangeInfoKHR* first_range;
                VkDeviceSize at, size, scratch_at;
            };
            std::vector<Parts> parts(count);
            std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds(count);
            VkDeviceSize all_size = 0, all_scratch = 0;
            for (std::size_t i = 0; i < count; ++i) {
                const auto& model = from->models[i];
                auto& part = parts[i];
                part = {};
                const std::uint32_t counts[] = {model.closed, model.pierced};
                for (std::uint32_t k = 0; k < 2; ++k) {
                    auto& geometry = part.two[k];
                    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
                    geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
                    geometry.flags = k == 0 ? VK_GEOMETRY_OPAQUE_BIT_KHR : VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
                    auto& t = geometry.geometry.triangles;
                    t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
                    t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
                    t.vertexData.deviceAddress = places.address;
                    t.vertexStride = sizeof from->places[0];
                    t.maxVertex = static_cast<std::uint32_t>(from->places.size() - 1);
                    t.indexType = VK_INDEX_TYPE_NONE_KHR;
                    part.ranges[k] = {counts[k], 0, (model.first + (k ? model.closed : 0)) * 3, 0};
                }
                part.first_range = part.ranges;
                auto& build = builds[i];
                build = {};
                build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
                build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
                build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
                build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
                build.geometryCount = 2;
                build.pGeometries = part.two;
                VkAccelerationStructureBuildSizesInfoKHR sizes{};
                sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
                GetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, counts, &sizes);
                part.at = all_size, part.size = sizes.accelerationStructureSize, part.scratch_at = all_scratch;
                all_size += up_to(sizes.accelerationStructureSize, 256);
                all_scratch += up_to(sizes.buildScratchSize, scratch_step);
            }
            need(built, all_size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false);
            need(scratch, all_scratch + scratch_step, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
            const auto scratch_start = up_to(scratch.address, scratch_step);
            std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> ranges(count);
            for (std::size_t i = 0; i < count; ++i) {
                models.push_back(make_structure(built, parts[i].at, parts[i].size, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR));
                builds[i].dstAccelerationStructure = models.back();
                builds[i].scratchData.deviceAddress = scratch_start + parts[i].scratch_at;
                ranges[i] = parts[i].ranges;
                VkAccelerationStructureDeviceAddressInfoKHR where{};
                where.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
                where.accelerationStructure = models.back();
                addresses.push_back(GetAccelerationStructureDeviceAddressKHR(device, &where));
            }
            VkCommandBufferBeginInfo begin{};
            begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            check(BeginCommandBuffer(command, &begin), "vkBeginCommandBuffer");
            CmdBuildAccelerationStructuresKHR(command, static_cast<std::uint32_t>(count), builds.data(), ranges.data());
            check(EndCommandBuffer(command), "vkEndCommandBuffer");
            VkSubmitInfo submit{};
            submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &command;
            check(QueueSubmit(queue, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit");
            check(QueueWaitIdle(queue), "vkQueueWaitIdle");
        } catch (...) {
            destroy(places);
            destroy(scratch);
            throw;
        }
        destroy(places);
        destroy(scratch);
        shapes = from;
    }

    void make_pictures(int wide, int high) {
        check(DeviceWaitIdle(device), "vkDeviceWaitIdle");
        width = height = 0;
        make(seen, wide, high, VK_FORMAT_R32G32B32A32_SFLOAT);
        for (auto* picture : {&mirrored, &lights, &lights_between}) make(*picture, wide, high, VK_FORMAT_R16G16B16A16_SFLOAT);
        make(finished, wide, high, VK_FORMAT_R8G8B8A8_UNORM);
        make(distances, wide, high, VK_FORMAT_R32_SFLOAT);
        make(motion, wide, high, VK_FORMAT_R16G16_SFLOAT);
        width = wide, height = high;
    }

    // Each picture

    VkAccelerationStructureGeometryKHR things_geometry(const Frame& frame) const {
        VkAccelerationStructureGeometryKHR geometry{};
        geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
        geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
        geometry.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
        geometry.geometry.instances.data.deviceAddress = up_to(frame.instances.address, 16);
        return geometry;
    }

    void place_things(VkCommandBuffer buffer, Frame& frame, const World& world) {
        const auto count = static_cast<std::uint32_t>(world.things.size());
        need(frame.instances, count * sizeof(VkAccelerationStructureInstanceKHR) + 16, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true);
        need(frame.things, count * sizeof(Thing), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        std::vector<VkAccelerationStructureInstanceKHR> instances;
        std::vector<Thing> things;
        instances.reserve(count);
        things.reserve(count);
        for (const auto& thing : world.things) {
            const auto& model = shapes->models[thing.model];
            VkAccelerationStructureInstanceKHR instance{};
            std::memcpy(&instance.transform, thing.place, sizeof instance.transform);
            instance.instanceCustomIndex = model.closed & 0xffffff;
            instance.mask = 0xff;
            instance.accelerationStructureReference = addresses[thing.model];
            instances.push_back(instance);
            Thing to{model.first, thing.materials, {}};
            const auto place = places_before.find(thing.id);
            std::copy_n(place != places_before.end() ? place->second : thing.place, 12, to.before);
            things.push_back(to);
        }
        std::memcpy(frame.instances.bytes + (up_to(frame.instances.address, 16) - frame.instances.address), instances.data(), count * sizeof instances[0]);
        std::memcpy(frame.things.bytes, things.data(), count * sizeof things[0]);

        const auto geometry = things_geometry(frame);
        VkAccelerationStructureBuildGeometryInfoKHR build{};
        build.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
        build.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
        build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
        build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
        build.geometryCount = 1;
        build.pGeometries = &geometry;
        if (!frame.top || frame.room < count) {
            const auto room = count + count / 2;
            VkAccelerationStructureBuildSizesInfoKHR sizes{};
            sizes.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
            GetAccelerationStructureBuildSizesKHR(device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build, &room, &sizes);
            if (frame.top) DestroyAccelerationStructureKHR(device, frame.top, nullptr);
            frame.top = VK_NULL_HANDLE;
            need(frame.top_memory, sizes.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false);
            need(frame.scratch, sizes.buildScratchSize + scratch_step, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false);
            frame.top = make_structure(frame.top_memory, 0, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR);
            frame.room = room;
        }
        build.dstAccelerationStructure = frame.top;
        build.scratchData.deviceAddress = up_to(frame.scratch.address, scratch_step);
        const VkAccelerationStructureBuildRangeInfoKHR range{count, 0, 0, 0};
        const auto* ranges = &range;
        CmdBuildAccelerationStructuresKHR(buffer, 1, &build, &ranges);
        VkMemoryBarrier built_now{};
        built_now.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        built_now.srcAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;
        built_now.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &built_now, 0, nullptr, 0, nullptr);
    }

    void write_materials(Frame& frame, const View& view) {
        const auto& from = view.world->materials;
        std::vector<Material> materials(from.size());
        for (std::size_t i = 0; i < from.size(); ++i) {
            auto& to = materials[i];
            std::copy(std::begin(from[i].at), std::end(from[i].at), to.at);
            to.image = view.image_of[i];
            const auto& light = to.image >= 0 ? view.images[static_cast<std::size_t>(to.image)].light : view.plain[i];
            std::copy(light.begin(), light.end(), to.light);
            to.kind = static_cast<std::uint32_t>(from[i].kind);
        }
        need(frame.materials, materials.size() * sizeof(Material), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
        std::memcpy(frame.materials.bytes, materials.data(), materials.size() * sizeof(Material));
    }

    // Whether nothing of the last picture is in this one, because another camera shows it.
    static bool another_view(const Before& last, const World& world, const float* lens) {
        if (!last.known || last.world->shapes != world.shapes) return true;
        float far = 0, same_way = 0;
        for (std::size_t row = 0; row < 3; ++row) {
            const float by = world.camera[row * 4 + 3] - last.camera[row * 4 + 3];
            far += by * by;
            same_way += world.camera[row * 4 + 2] * last.camera[row * 4 + 2];
        }
        const float zoom = lens[1] / last.lens[1];
        return far > 25 * 25 || same_way < 0.8f || zoom > 1.5f || zoom < 1 / 1.5f;
    }

    // What has moved since the last picture, which this one then takes the place of.
    void compare(Settings& s, const View& view, const Moves& moves) {
        const auto& world = *view.world;
        places_before.clear();
        if (!moves.wanted) {
            before = {};
            return;
        }
        s.moves = 1;
        s.jitter[0] = moves.right / static_cast<float>(width), s.jitter[1] = moves.down / static_cast<float>(height);
        ++times;
        s.grain[0] = std::fmod(static_cast<float>(times % 1024) * 0.61803399f, 1.0f), s.grain[1] = std::fmod(static_cast<float>(times % 1024) * 0.75487767f, 1.0f);
        cut = another_view(before, world, s.lens);
        if (cut) {
            std::copy(std::begin(s.camera), std::end(s.camera), s.camera_before);
            std::copy(std::begin(s.lens), std::end(s.lens), s.lens_before);
        } else {
            std::copy(std::begin(before.camera), std::end(before.camera), s.camera_before);
            std::copy(std::begin(before.lens), std::end(before.lens), s.lens_before);
            for (const auto& thing : before.world->things) places_before.emplace(thing.id, thing.place);
            if (view.sky && view.sky_seen) {
                float across = view.sky_x - before.sky_at[0];
                across -= std::round(across); // it repeats itself
                s.sky_moved[0] = across / view.sky_width, s.sky_moved[1] = (view.sky_y - before.sky_at[1]) / view.sky_height;
            }
        }
        next = {true, {}, {s.lens[0], s.lens[1]}, {view.sky_x, view.sky_y}, view.world};
        std::copy(std::begin(s.camera), std::end(s.camera), next.camera);
    }

    Settings write_settings(Frame& frame, const View& view, const Options& options, const Moves& moves) {
        const auto& world = *view.world;
        Settings s{};
        std::copy(std::begin(world.camera), std::end(world.camera), s.camera);
        s.lens[0] = world.half_height * view.aspect, s.lens[1] = world.half_height;
        std::copy(std::begin(world.sun), std::end(world.sun), s.sun);
        // It looks along the third column, backwards.
        const float ahead[] = {-world.camera[2], -world.camera[6], -world.camera[10]};
        if (view.sky && view.sky_seen && std::fabs(ahead[1]) < 0.7f) {
            const float across = 2 * std::atan(s.lens[0]), down = 2 * std::atan(s.lens[1]);
            sky_scale[0] = view.sky_width / across, sky_scale[1] = view.sky_height / down;
            sky_at[0] = view.sky_x - std::atan2(ahead[0], -ahead[2]) * sky_scale[0];
            sky_at[1] = view.sky_y + std::asin(ahead[1]) * sky_scale[1];
        }
        std::copy(std::begin(sky_at), std::end(sky_at), s.sky_at);
        std::copy(std::begin(sky_scale), std::end(sky_scale), s.sky_scale);
        s.sky = view.sky ? 0 : -1;
        if (view.sky) std::copy(view.images[0].light.begin(), view.images[0].light.end(), s.sky_shade);
        std::copy(view.below_sky.begin(), view.below_sky.end(), s.below_sky);
        std::copy(view.sky_light.begin(), view.sky_light.end(), s.sky_light);
        s.sun_light = world.weather == 3 ? 0.0f : world.weather == 2 ? 0.85f : 1.0f;
        s.sun_size = world.weather == 2 ? 0.02f : 0.01f;
        s.wet = world.weather == 3 ? 1.0f : 0.0f;
        s.time = std::fmod(std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count(), 3600.0f);
        constexpr int shadow[] = {2, 4, 8}, corner[] = {3, 5, 10}, mirror[] = {1, 2, 4};
        const auto quality = static_cast<std::size_t>(std::clamp(options.quality, 0, 2));
        s.shadow_rays = shadow[quality], s.corner_rays = corner[quality], s.mirror_rays = mirror[quality];
        // The light changes slowly from pixel to pixel, so large views get by with fewer places.
        s.divide = quality == 0 || (quality == 1 && width * height > 2'800'000) ? 2 : 1;
        s.lights = options.lights, s.mirrors = options.mirrors;
        compare(s, view, moves);
        std::memcpy(frame.settings.bytes, &s, sizeof s);
        return s;
    }

    void write_set(const Frame& frame, const View& view) {
        const Buffer* const from[] = {&frame.settings, nullptr, &triangles, &frame.things, &frame.materials};
        VkDescriptorBufferInfo buffers[5]{};
        VkDescriptorImageInfo pictures[binding_count]{};
        const Sheet* const storage[binding_count] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &seen, &mirrored, &lights, &lights_between, &finished, nullptr, &distances, &motion};
        std::vector<VkDescriptorImageInfo> images;
        for (const auto& image : view.images) images.push_back({image.sampler, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        VkWriteDescriptorSetAccelerationStructureKHR top{};
        top.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR;
        top.accelerationStructureCount = 1;
        top.pAccelerationStructures = &frame.top;
        std::vector<VkWriteDescriptorSet> writes;
        for (std::uint32_t i = 0; i < binding_count; ++i) {
            VkWriteDescriptorSet write{};
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = frame.set;
            write.dstBinding = i;
            write.descriptorCount = 1;
            if (i == world_at) {
                write.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
                write.pNext = &top;
            } else if (i <= materials_at) {
                write.descriptorType = i == settings_at ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                buffers[i] = {from[i]->buffer, 0, VK_WHOLE_SIZE};
                write.pBufferInfo = &buffers[i];
            } else if (i == view_at) {
                write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                pictures[i] = {sampler, drawn, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                write.pImageInfo = &pictures[i];
            } else if (i == images_at) {
                if (images.empty()) continue;
                write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                write.descriptorCount = static_cast<std::uint32_t>(images.size());
                write.pImageInfo = images.data();
            } else {
                write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                pictures[i] = {VK_NULL_HANDLE, storage[i]->view, VK_IMAGE_LAYOUT_GENERAL};
                write.pImageInfo = &pictures[i];
            }
            writes.push_back(write);
        }
        UpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    }

    void after_shader(VkCommandBuffer buffer) {
        VkMemoryBarrier written{};
        written.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        written.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        written.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &written, 0, nullptr, 0, nullptr);
    }
    void dispatch(VkCommandBuffer buffer, VkPipeline pipeline, int divide, Step step = {}) {
        CmdBindPipeline(buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        CmdPushConstants(buffer, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof step, &step);
        const auto groups = [&](int size) { return static_cast<std::uint32_t>(((size + divide - 1) / divide + 7) / 8); };
        CmdDispatch(buffer, groups(width), groups(height), 1);
    }

    void record(VkCommandBuffer buffer, Frame& frame, const View& view, const Options& options, const Moves& moves) {
        // Only these can fail, and they do so before they add commands.
        write_materials(frame, view);
        const auto settings = write_settings(frame, view, options, moves);
        place_things(buffer, frame, *view.world);
        write_set(frame, view);
        if (moves.wanted) before = std::move(next);

        // The other frame may still use the pictures, and this one has just drawn the view.
        VkImageMemoryBarrier begin[picture_count]{};
        const auto all_pictures = pictures();
        for (std::size_t i = 0; i < picture_count; ++i) {
            begin[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            begin[i].srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            begin[i].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            begin[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            begin[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            begin[i].srcQueueFamilyIndex = begin[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            begin[i].image = all_pictures[i]->image;
            begin[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        }
        VkMemoryBarrier drawn_now{};
        drawn_now.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        drawn_now.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        drawn_now.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &drawn_now, 0, nullptr, picture_count, begin);

        CmdBindDescriptorSets(buffer, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &frame.set, 0, nullptr);
        dispatch(buffer, trace, 1);
        after_shader(buffer);
        if (options.lights) {
            dispatch(buffer, light, settings.divide);
            after_shader(buffer);
            for (const auto& step : {Step{1, 0}, Step{2, 1}, Step{1, 0}, Step{3, 1}}) {
                dispatch(buffer, smooth_light, settings.divide, step);
                after_shader(buffer);
            }
        }
        dispatch(buffer, compose, 1);

        VkImageMemoryBarrier end[] = {begin[4], begin[5], begin[6]};
        for (auto& one : end) {
            one.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            one.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
            one.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        CmdPipelineBarrier(buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0,
                           nullptr, 3, end);
    }
};

const std::vector<const char*>& Rays::extensions() {
    static const std::vector<const char*> names{VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME};
    return names;
}

void* Rays::features(Features& wanted) {
    wanted.more.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    wanted.shapes.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
    wanted.queries.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
    wanted.more.pNext = &wanted.shapes;
    wanted.shapes.pNext = &wanted.queries;
    wanted.more.bufferDeviceAddress = wanted.more.descriptorIndexing = wanted.more.runtimeDescriptorArray = wanted.more.descriptorBindingPartiallyBound =
        wanted.more.shaderSampledImageArrayNonUniformIndexing = wanted.more.scalarBlockLayout = VK_TRUE;
    wanted.shapes.accelerationStructure = wanted.queries.rayQuery = VK_TRUE;
    return &wanted.more;
}

bool Rays::possible(const Card& card) {
    const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(card.get(card.instance, "vkGetPhysicalDeviceProperties"));
    const auto names = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties>(card.get(card.instance, "vkEnumerateDeviceExtensionProperties"));
    const auto features2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(card.get(card.instance, "vkGetPhysicalDeviceFeatures2"));
    if (!properties || !names || !features2) return false;
    VkPhysicalDeviceProperties about;
    properties(card.card, &about);
    if (about.apiVersion < VK_API_VERSION_1_2) return false;
    if (std::min(about.limits.maxPerStageDescriptorSampledImages, about.limits.maxPerStageDescriptorSamplers) < most_images + 1) return false;
    // NVIDIA's driver also traces rays on some GTX cards, but without hardware for it, far too slowly.
    if (std::strstr(about.deviceName, "GTX")) return false;
    std::uint32_t count = 0;
    names(card.card, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> all(count);
    names(card.card, nullptr, &count, all.data());
    for (const auto* wanted : extensions())
        if (std::none_of(all.begin(), all.end(), [&](const auto& e) { return std::strcmp(e.extensionName, wanted) == 0; })) return false;
    Features can;
    features(can);
    can.more.bufferDeviceAddress = VK_FALSE;
    VkPhysicalDeviceFeatures2 ask{};
    ask.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    ask.pNext = &can.more;
    features2(card.card, &ask);
    return can.more.bufferDeviceAddress && can.more.runtimeDescriptorArray && can.more.descriptorBindingPartiallyBound && can.more.shaderSampledImageArrayNonUniformIndexing &&
           can.more.scalarBlockLayout && can.shapes.accelerationStructure && can.queries.rayQuery;
}

Rays::Rays(const Card& card, VkDevice device, VkQueue queue, std::uint32_t family, PFN_vkGetDeviceProcAddr get, VkPipelineCache shaders) : work_(std::make_unique<Work>()) {
    work_->device = device, work_->queue = queue;
    work_->open(card, family, get, shaders);
}
Rays::~Rays() = default;

void Rays::prepare(const View& view, VkImageView drawn, int width, int height) {
    if (work_->shapes != view.world->shapes) work_->load(view.world->shapes);
    if (work_->width != width || work_->height != height) work_->make_pictures(width, height);
    work_->drawn = drawn;
}

void Rays::record(VkCommandBuffer buffer, std::size_t frame, const View& view, const Options& options, const Moves& moves) {
    work_->record(buffer, work_->all[frame], view, options, moves);
}
Rays::Picture Rays::finished() const { return {work_->finished.image, work_->finished.view, work_->finished.format}; }
Rays::Picture Rays::distances() const { return {work_->distances.image, work_->distances.view, work_->distances.format}; }
Rays::Picture Rays::motion() const { return {work_->motion.image, work_->motion.view, work_->motion.format}; }
bool Rays::cut() const { return work_->cut; }
