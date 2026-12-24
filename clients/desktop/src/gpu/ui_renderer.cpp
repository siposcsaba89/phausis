#include "gpu/ui_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <span>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/DecorationTypes.h>
#include <RmlUi/Core/Dictionary.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/Vertex.h>

namespace desktop::gpu
{
namespace
{
constexpr uint32_t VERTEX_CODE[] =
#include "ui.vert.inc"
    ;
constexpr uint32_t COLOUR_CODE[] =
#include "colour.frag.inc"
    ;
constexpr uint32_t TEXTURE_CODE[] =
#include "texture.frag.inc"
    ;
constexpr uint32_t MARKED_TEXTURE_CODE[] =
#include "marked_texture.frag.inc"
    ;
constexpr uint32_t GRADIENT_CODE[] =
#include "gradient.frag.inc"
    ;

constexpr size_t MAX_COLOUR_STOPS = 16;
constexpr uint32_t SETS_IN_POOL = 256;
constexpr uint32_t GRADIENTS_IN_POOL = 32;

struct Constants
{
    Rml::Matrix4f transform;
    Rml::Vector2f translation;
};

/// The constants of to_screen.glsl, in their order.
struct ScreenConstants
{
    VkBool32 converts;
    ColourMatrix matrix;
};

/// The same layout as in gradient.frag.
struct GradientData
{
    float colours[MAX_COLOUR_STOPS][4];
    float positions[MAX_COLOUR_STOPS];
    float p[2];
    float v[2];
    int32_t kind;
    int32_t repeating;
    int32_t count;
    int32_t padding;
};

OwnedShader load(VkDevice device, std::span<const uint32_t> code)
{
    const VkShaderModuleCreateInfo info{.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = code.size_bytes(),
        .pCode = code.data()};
    return create<OwnedShader>(device, vkCreateShaderModule, info, "loading a shader");
}

std::optional<GradientData> gradientData(const Rml::String & name, const Rml::Dictionary & parameters)
{
    GradientData data{};
    const auto set = [](float (&target)[2], Rml::Vector2f value) {
        target[0] = value.x;
        target[1] = value.y;
    };
    if (name == "linear-gradient")
    {
        const auto start = Rml::Get(parameters, "p0", Rml::Vector2f(0.0f));
        set(data.p, start);
        set(data.v, Rml::Get(parameters, "p1", Rml::Vector2f(0.0f)) - start);
    }
    else if (name == "radial-gradient")
    {
        data.kind = 1;
        const auto radius = Rml::Get(parameters, "radius", Rml::Vector2f(1.0f));
        set(data.p, Rml::Get(parameters, "center", Rml::Vector2f(0.0f)));
        set(data.v, {1.0f / radius.x, 1.0f / radius.y});
    }
    else if (name == "conic-gradient")
    {
        data.kind = 2;
        const float angle = Rml::Get(parameters, "angle", 0.0f);
        set(data.p, Rml::Get(parameters, "center", Rml::Vector2f(0.0f)));
        set(data.v, {std::cos(angle), std::sin(angle)});
    }
    else
        return std::nullopt;

    data.repeating = Rml::Get(parameters, "repeating", false);
    const auto list = parameters.find("color_stop_list");
    if (list == parameters.end())
        return std::nullopt;
    const auto & stops = list->second.GetReference<Rml::ColorStopList>();
    data.count = int32_t(std::min(stops.size(), MAX_COLOUR_STOPS));
    for (int32_t i = 0; i < data.count; ++i)
    {
        for (int c = 0; c < 4; ++c)
            data.colours[i][c] = float(stops[i].color[c]) / 255.0f;
        data.positions[i] = stops[i].position.number;
    }
    return data;
}
}

struct UiRenderer::Geometry
{
    Buffer buffer;
    VkDeviceSize index_offset = 0;
    uint32_t count = 0;
};

struct UiRenderer::Shader
{
    Buffer buffer;
    Set set;
};

struct UiRenderer::Texture : UiTexture
{
    Image image;
    VkDescriptorPool pool = nullptr;
};

template <typename Function>
auto UiRenderer::guarded(Function function) -> decltype(function())
{
    try
    {
        return function();
    }
    catch (const std::exception & error)
    {
        if (!m_failure)
            m_failure = error.what();
        return {};
    }
}

UiRenderer::UiRenderer(Device & device, VkFormat format) :
    m_device(device), m_format(format)
{
    chooseStencilFormat();
    createLayouts();
    VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR};
    m_repeating = create<OwnedSampler>(m_device, vkCreateSampler, sampler, "creating a sampler");
    sampler.addressModeU = sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    m_clamping = create<OwnedSampler>(m_device, vkCreateSampler, sampler, "creating a sampler");
    const VkCommandPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
        .queueFamilyIndex = m_device.info().family};
    m_upload_pool = create<OwnedCommandPool>(m_device, vkCreateCommandPool, pool, "creating commands");
    createRenderPass();
    m_pipelines = createPipelines({});
}

UiRenderer::~UiRenderer()
{
    m_device.waitForAll();
    collectGarbage(UINT64_MAX);
    for (const auto & destroy : m_fresh_garbage)
        destroy();
}

void UiRenderer::chooseStencilFormat()
{
    // The packed format is several times faster than S8_UINT on some chips.
    for (const VkFormat format : {VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_S8_UINT})
    {
        VkImageFormatProperties image;
        if (vkGetPhysicalDeviceImageFormatProperties(m_device.info().handle, format, VK_IMAGE_TYPE_2D,
                VK_IMAGE_TILING_OPTIMAL, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 0, &image) == VK_SUCCESS &&
            image.sampleCounts & m_samples)
        {
            m_stencil_format = format;
            return;
        }
    }
    throw Failure("the graphics chip has no stencil format");
}

void UiRenderer::createLayouts()
{
    const auto create_layout = [&](VkDescriptorType type, OwnedSetLayout & layout, OwnedPipelineLayout & pipeline) {
        const VkDescriptorSetLayoutBinding binding{.descriptorType = type,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
        const VkDescriptorSetLayoutCreateInfo info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .bindingCount = 1,
            .pBindings = &binding};
        layout = create<OwnedSetLayout>(m_device, vkCreateDescriptorSetLayout, info, "creating a layout");
        const VkPushConstantRange range{.stageFlags = VK_SHADER_STAGE_VERTEX_BIT, .size = sizeof(Constants)};
        const VkPipelineLayoutCreateInfo pipeline_info{.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .setLayoutCount = 1,
            .pSetLayouts = layout.address(),
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &range};
        pipeline = create<OwnedPipelineLayout>(m_device, vkCreatePipelineLayout, pipeline_info, "creating a layout");
    };
    create_layout(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, m_image_layout, m_image_pipeline_layout);
    create_layout(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, m_buffer_layout, m_buffer_pipeline_layout);
}

void UiRenderer::createRenderPass()
{
    const VkAttachmentDescription target{.format = m_format,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentDescription samples = target;
    samples.samples = m_samples;
    samples.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    samples.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    const VkAttachmentDescription mask{.format = m_stencil_format,
        .samples = m_samples,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    const VkAttachmentDescription attachments[] = {samples, mask, target};
    const VkAttachmentReference colour_reference{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference mask_reference{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference resolve_reference{2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkSubpassDescription subpass{.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colour_reference,
        .pResolveAttachments = &resolve_reference,
        .pDepthStencilAttachment = &mask_reference};
    const VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags access = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    const VkSubpassDependency dependency{.srcSubpass = VK_SUBPASS_EXTERNAL,
        .dstSubpass = 0,
        .srcStageMask = stages,
        .dstStageMask = stages,
        .srcAccessMask = access,
        .dstAccessMask = access | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT};
    const VkRenderPassCreateInfo info{.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
        .attachmentCount = 3,
        .pAttachments = attachments,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = 1,
        .pDependencies = &dependency};
    m_render_pass = create<OwnedRenderPass>(m_device, vkCreateRenderPass, info, "creating a render pass");
}

UiRenderer::Pipelines UiRenderer::createPipelines(const std::optional<ColourMatrix> & matrix)
{
    Pipelines pipelines;
    const ScreenConstants screen{VkBool32(matrix.has_value()), matrix.value_or(ColourMatrix{})};
    std::array<VkSpecializationMapEntry, 1 + std::tuple_size_v<ColourMatrix>> entries;
    for (uint32_t i = 0; i < entries.size(); ++i)
        entries[i] = {i, uint32_t(i * sizeof(float)), sizeof(float)};
    const VkSpecializationInfo constants{uint32_t(entries.size()), entries.data(), sizeof(screen), &screen};
    const OwnedShader vertex = load(m_device, VERTEX_CODE);
    const OwnedShader fragments[] = {load(m_device, COLOUR_CODE), load(m_device, TEXTURE_CODE),
                                     load(m_device, GRADIENT_CODE), load(m_device, MARKED_TEXTURE_CODE)};

    const VkVertexInputBindingDescription binding{.stride = sizeof(Rml::Vertex)};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Rml::Vertex, position)},
        {1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Rml::Vertex, colour)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Rml::Vertex, tex_coord)}};
    const VkPipelineVertexInputStateCreateInfo input{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = 3,
        .pVertexAttributeDescriptions = attributes};
    const VkPipelineInputAssemblyStateCreateInfo assembly{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    const VkPipelineViewportStateCreateInfo viewport{.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1};
    const VkPipelineRasterizationStateCreateInfo raster{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .cullMode = VK_CULL_MODE_NONE,
        .lineWidth = 1.0f};
    const VkPipelineMultisampleStateCreateInfo multisample{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = m_samples};
    const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
                                             VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                             VK_DYNAMIC_STATE_STENCIL_REFERENCE};
    const VkPipelineDynamicStateCreateInfo dynamic{.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 4,
        .pDynamicStates = dynamic_states};

    for (int i = 0; i < PIPELINE_COUNT; ++i)
    {
        const bool mask = i == MASK_REPLACE || i == MASK_ADD;
        const VkPipelineShaderStageCreateInfo stages[] = {
            {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
             .stage = VK_SHADER_STAGE_VERTEX_BIT,
             .module = vertex,
             .pName = "main"},
            {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
             .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
             .module = fragments[mask ? COLOUR : i],
             .pName = "main",
             .pSpecializationInfo = matrix ? &constants : nullptr}};
        const VkStencilOpState face{.failOp = VK_STENCIL_OP_KEEP,
            .passOp = i == MASK_REPLACE ? VK_STENCIL_OP_REPLACE :
                i == MASK_ADD ? VK_STENCIL_OP_INCREMENT_AND_CLAMP : VK_STENCIL_OP_KEEP,
            .depthFailOp = VK_STENCIL_OP_KEEP,
            .compareOp = mask ? VK_COMPARE_OP_ALWAYS : VK_COMPARE_OP_EQUAL,
            .writeMask = 0xff};
        const VkPipelineDepthStencilStateCreateInfo depth{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
            .stencilTestEnable = VK_TRUE,
            .front = face,
            .back = face};
        const VkPipelineColorBlendAttachmentState blend{.blendEnable = VK_TRUE,
            .srcColorBlendFactor = VK_BLEND_FACTOR_ONE,
            .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
            .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .colorWriteMask = mask ? 0u : 0xfu};
        const VkPipelineColorBlendStateCreateInfo blending{
            .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
            .attachmentCount = 1,
            .pAttachments = &blend};
        const VkGraphicsPipelineCreateInfo info{.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .stageCount = 2,
            .pStages = stages,
            .pVertexInputState = &input,
            .pInputAssemblyState = &assembly,
            .pViewportState = &viewport,
            .pRasterizationState = &raster,
            .pMultisampleState = &multisample,
            .pDepthStencilState = &depth,
            .pColorBlendState = &blending,
            .pDynamicState = &dynamic,
            .layout = i == GRADIENT ? m_buffer_pipeline_layout : m_image_pipeline_layout,
            .renderPass = m_render_pass};
        VkPipeline pipeline = nullptr;
        check(vkCreateGraphicsPipelines(m_device, nullptr, 1, &info, nullptr, &pipeline), "creating a pipeline");
        pipelines[i] = {m_device, pipeline};
    }
    return pipelines;
}

void UiRenderer::convertColours(const std::optional<ColourMatrix> & matrix)
{
    Pipelines converting = matrix ? createPipelines(matrix) : Pipelines();
    m_device.waitForAll();
    m_converting = std::move(converting);
}

void UiRenderer::beginFrame(VkCommandBuffer commands, VkExtent2D size, bool converts)
{
    m_used = converts && m_converting.front() ? &m_converting : &m_pipelines;
    collectGarbage(m_device.finished());
    m_commands = commands;
    m_size = size;
    m_bound = -1;
    m_projection = Rml::Matrix4f::FromRows({2.0f / float(size.width), 0.0f, 0.0f, -1.0f},
        {0.0f, 2.0f / float(size.height), 0.0f, -1.0f}, {0.0f, 0.0f, 0.00005f, 0.5f}, {0.0f, 0.0f, 0.0f, 1.0f});
    m_transform = m_projection;
    m_mask_enabled = false;
    m_mask_value = 1;
    const VkViewport viewport{0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f};
    vkCmdSetViewport(m_commands, 0, 1, &viewport);
    EnableScissorRegion(false);
    applyStencil();
}

VkCommandBuffer UiRenderer::endFrame()
{
    m_commands = nullptr;
    if (m_uploads)
        check(vkEndCommandBuffer(m_uploads), "recording commands");
    return m_uploads;
}

void UiRenderer::frameSubmitted(uint64_t number)
{
    if (m_uploads)
        m_used_uploads.push_back({number, std::exchange(m_uploads, nullptr)});
    for (auto & destroy : m_fresh_garbage)
        m_garbage.push_back({number, std::move(destroy)});
    m_fresh_garbage.clear();
}

void UiRenderer::throwFailure()
{
    if (m_failure)
        throw Failure(*std::exchange(m_failure, std::nullopt));
}

VkRenderPass UiRenderer::renderPass() const
{
    return m_render_pass;
}

VkSampleCountFlagBits UiRenderer::samples() const
{
    return m_samples;
}

VkFormat UiRenderer::stencilFormat() const
{
    return m_stencil_format;
}

void UiRenderer::applyStencil()
{
    vkCmdSetStencilCompareMask(m_commands, VK_STENCIL_FACE_FRONT_AND_BACK, m_mask_enabled ? 0xff : 0);
    vkCmdSetStencilReference(m_commands, VK_STENCIL_FACE_FRONT_AND_BACK, m_mask_value);
}

void UiRenderer::retire(std::function<void()> destroy)
{
    m_fresh_garbage.push_back(std::move(destroy));
}

void UiRenderer::collectGarbage(uint64_t finished)
{
    while (!m_garbage.empty() && m_garbage.front().number <= finished)
    {
        m_garbage.front().destroy();
        m_garbage.pop_front();
    }
    std::erase_if(m_used_uploads, [&](const Upload & used) {
        if (used.number > finished)
            return false;
        vkFreeCommandBuffers(m_device, m_upload_pool, 1, &used.commands);
        return true;
    });
}

UiRenderer::Set UiRenderer::createSet(VkDescriptorType type)
{
    const VkDescriptorSetLayout layout =
        type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? m_buffer_layout : m_image_layout;
    VkDescriptorSetAllocateInfo info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorSetCount = 1,
        .pSetLayouts = &layout};
    Set result;
    for (const OwnedDescriptorPool & pool : m_pools)
    {
        info.descriptorPool = result.pool = pool;
        if (vkAllocateDescriptorSets(m_device, &info, &result.set) == VK_SUCCESS)
            return result;
    }
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SETS_IN_POOL - GRADIENTS_IN_POOL},
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, GRADIENTS_IN_POOL}};
    const VkDescriptorPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
        .maxSets = SETS_IN_POOL,
        .poolSizeCount = 2,
        .pPoolSizes = sizes};
    m_pools.push_back(create<OwnedDescriptorPool>(m_device, vkCreateDescriptorPool, pool_info,
        "creating a descriptor pool"));
    info.descriptorPool = result.pool = m_pools.back();
    check(vkAllocateDescriptorSets(m_device, &info, &result.set), "creating a descriptor");
    return result;
}

VkDescriptorSet UiRenderer::createPictureSet()
{
    return createSet(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER).set;
}

void UiRenderer::pointPictureSet(VkDescriptorSet set, VkImageView view, VkSampler sampler)
{
    const VkDescriptorImageInfo image{sampler ? sampler : VkSampler(m_clamping), view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = set,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &image};
    vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
}

Rml::CompiledGeometryHandle UiRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
    Rml::Span<const int> indices)
{
    return guarded([&]() -> Rml::CompiledGeometryHandle {
        auto geometry = std::make_unique<Geometry>();
        const size_t vertex_bytes = vertices.size() * sizeof(Rml::Vertex);
        const size_t index_bytes = indices.size() * sizeof(int);
        geometry->index_offset = vertex_bytes;
        geometry->count = uint32_t(indices.size());
        geometry->buffer = Buffer(m_device.allocator(), vertex_bytes + index_bytes,
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(geometry->buffer.data(), vertices.data(), vertex_bytes);
        std::memcpy(geometry->buffer.data() + vertex_bytes, indices.data(), index_bytes);
        geometry->buffer.flush();
        return Rml::CompiledGeometryHandle(geometry.release());
    });
}

void UiRenderer::draw(const Geometry & geometry, Rml::Vector2f translation, Pipeline pipeline, VkDescriptorSet set)
{
    const VkPipelineLayout layout = pipeline == GRADIENT ? m_buffer_pipeline_layout : m_image_pipeline_layout;
    if (m_bound != pipeline)
    {
        vkCmdBindPipeline(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, (*m_used)[pipeline]);
        m_bound = pipeline;
    }
    if (set)
        vkCmdBindDescriptorSets(m_commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    const Constants constants{m_transform, translation};
    vkCmdPushConstants(m_commands, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(constants), &constants);
    const VkBuffer buffer = geometry.buffer;
    const VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(m_commands, 0, 1, &buffer, &offset);
    vkCmdBindIndexBuffer(m_commands, buffer, geometry.index_offset, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(m_commands, geometry.count, 1, 0, 0, 0);
}

void UiRenderer::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
    Rml::TextureHandle texture)
{
    const auto * image = reinterpret_cast<const UiTexture *>(texture);
    if (image && !image->set)
        return;
    draw(*reinterpret_cast<const Geometry *>(geometry), translation,
        !image ? COLOUR : image->marks_clipping ? MARKED_TEXTURE : TEXTURE, image ? image->set : nullptr);
}

void UiRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle handle)
{
    retire([geometry = reinterpret_cast<Geometry *>(handle)] { delete geometry; });
}

Rml::TextureHandle UiRenderer::LoadTexture(Rml::Vector2i &, const Rml::String & source)
{
    Rml::Log::Message(Rml::Log::LT_WARNING, "Picture files are not supported: %s", source.c_str());
    return {};
}

VkCommandBuffer UiRenderer::uploadCommands()
{
    if (m_uploads)
        return m_uploads;
    const VkCommandBufferAllocateInfo info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = m_upload_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    VkCommandBuffer commands = nullptr;
    check(vkAllocateCommandBuffers(m_device, &info, &commands), "creating commands");
    const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    check(vkBeginCommandBuffer(commands, &begin), "recording commands");
    return m_uploads = commands;
}

Rml::TextureHandle UiRenderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions)
{
    return guarded([&]() -> Rml::TextureHandle {
        const VkExtent2D size{uint32_t(dimensions.x), uint32_t(dimensions.y)};
        auto texture = std::make_unique<Texture>();
        texture->image = Image(m_device, m_device.allocator(), imageInfo(VK_FORMAT_R8G8B8A8_UNORM, size,
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
        auto staging = std::make_shared<Buffer>(m_device.allocator(), source.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging->data(), source.data(), source.size());
        staging->flush();

        const VkCommandBuffer commands = uploadCommands();
        imageBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            imageBarrier(texture->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                VK_ACCESS_TRANSFER_WRITE_BIT));
        const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {size.width, size.height, 1}};
        vkCmdCopyBufferToImage(commands, *staging, texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        imageBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            imageBarrier(texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
        retire([staging] {});

        const Set set = createSet(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
        texture->set = set.set;
        texture->pool = set.pool;
        texture->owned = true;
        const VkDescriptorImageInfo image{m_repeating, texture->image.view(),
                                          VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkWriteDescriptorSet write{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = texture->set,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = &image};
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
        return Rml::TextureHandle(static_cast<UiTexture *>(texture.release()));
    });
}

void UiRenderer::ReleaseTexture(Rml::TextureHandle handle)
{
    auto * base = reinterpret_cast<UiTexture *>(handle);
    if (!base || !base->owned)
        return;
    retire([this, texture = static_cast<Texture *>(base)] {
        vkFreeDescriptorSets(m_device, texture->pool, 1, &texture->set);
        delete texture;
    });
}

void UiRenderer::EnableScissorRegion(bool enable)
{
    if (enable)
        return;
    const VkRect2D all{{0, 0}, m_size};
    vkCmdSetScissor(m_commands, 0, 1, &all);
}

void UiRenderer::SetScissorRegion(Rml::Rectanglei region)
{
    const int width = int(m_size.width);
    const int height = int(m_size.height);
    const int left = std::clamp(region.Left(), 0, width);
    const int top = std::clamp(region.Top(), 0, height);
    const int right = std::clamp(region.Right(), left, width);
    const int bottom = std::clamp(region.Bottom(), top, height);
    const VkRect2D area{{left, top}, {uint32_t(right - left), uint32_t(bottom - top)}};
    vkCmdSetScissor(m_commands, 0, 1, &area);
}

void UiRenderer::EnableClipMask(bool enable)
{
    m_mask_enabled = enable;
    applyStencil();
}

void UiRenderer::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
    Rml::Vector2f translation)
{
    Pipeline pipeline = MASK_REPLACE;
    uint32_t written = 1;
    if (operation == Rml::ClipMaskOperation::Intersect)
    {
        pipeline = MASK_ADD;
        ++m_mask_value;
    }
    else
    {
        const bool inverse = operation == Rml::ClipMaskOperation::SetInverse;
        const VkClearAttachment attachment{.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT,
            .clearValue = {.depthStencil = {0.0f, inverse ? 1u : 0u}}};
        const VkClearRect area{.rect = {{0, 0}, m_size}, .layerCount = 1};
        vkCmdClearAttachments(m_commands, 1, &attachment, 1, &area);
        written = inverse ? 0 : 1;
        m_mask_value = 1;
    }
    vkCmdSetStencilReference(m_commands, VK_STENCIL_FACE_FRONT_AND_BACK, written);
    draw(*reinterpret_cast<const Geometry *>(geometry), translation, pipeline, nullptr);
    applyStencil();
}

void UiRenderer::SetTransform(const Rml::Matrix4f * transform)
{
    m_transform = transform ? m_projection * *transform : m_projection;
}

Rml::CompiledShaderHandle UiRenderer::CompileShader(const Rml::String & name, const Rml::Dictionary & parameters)
{
    const std::optional<GradientData> data = gradientData(name, parameters);
    if (!data)
    {
        Rml::Log::Message(Rml::Log::LT_WARNING, "This decorator is not supported: %s", name.c_str());
        return {};
    }
    return guarded([&]() -> Rml::CompiledShaderHandle {
        auto shader = std::make_unique<Shader>();
        shader->buffer = Buffer(m_device.allocator(), sizeof(*data), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        std::memcpy(shader->buffer.data(), &*data, sizeof(*data));
        shader->buffer.flush();
        shader->set = createSet(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
        const VkDescriptorBufferInfo buffer{shader->buffer, 0, sizeof(*data)};
        const VkWriteDescriptorSet write{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = shader->set.set,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
            .pBufferInfo = &buffer};
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
        return Rml::CompiledShaderHandle(shader.release());
    });
}

void UiRenderer::RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry,
    Rml::Vector2f translation, Rml::TextureHandle)
{
    draw(*reinterpret_cast<const Geometry *>(geometry), translation, GRADIENT,
        reinterpret_cast<const Shader *>(shader)->set.set);
}

void UiRenderer::ReleaseShader(Rml::CompiledShaderHandle handle)
{
    retire([this, shader = reinterpret_cast<Shader *>(handle)] {
        vkFreeDescriptorSets(m_device, shader->set.pool, 1, &shader->set.set);
        delete shader;
    });
}

Rml::LayerHandle UiRenderer::PushLayer()
{
    Rml::Log::Message(Rml::Log::LT_WARNING, "Layers are not supported: box-shadow, mask-image and filters");
    return {};
}

Rml::CompiledFilterHandle UiRenderer::CompileFilter(const Rml::String & name, const Rml::Dictionary &)
{
    Rml::Log::Message(Rml::Log::LT_WARNING, "This filter is not supported: %s", name.c_str());
    return {};
}
}
