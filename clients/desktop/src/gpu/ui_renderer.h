#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <RmlUi/Core/RenderInterface.h>
#include "gpu/device.h"

namespace desktop::gpu
{
using ColourMatrix = std::array<float, 9>;

/// What an Rml::TextureHandle points to. The set of a picture can change between frames.
struct UiTexture
{
    VkDescriptorSet set = nullptr;
    bool owned = false; /// by the renderer
    bool marks_clipping = false; /// black and white pixels get a colour
};

/// Draws the user interface with our device into our commands. It covers what our style sheets use: no box-shadow, no
/// filters, no mask-image and no picture files.
class UiRenderer final : public Rml::RenderInterface
{
public:
    static constexpr int FRAMES_IN_FLIGHT = 2;

    UiRenderer(Device & device, VkFormat format);
    ~UiRenderer() override;

    /// How the colours of a screen come out of linear sRGB, row by row, or empty for none. Waits for the graphics chip.
    void convertColours(const std::optional<ColourMatrix> & matrix);
    void beginFrame(VkCommandBuffer commands, VkExtent2D size, bool converts);
    /// Commands that must run before those of the frame, or null.
    VkCommandBuffer endFrame();
    void frameSubmitted(uint64_t number);
    /// Throws what went wrong while RmlUi was calling.
    void throwFailure();

    VkDescriptorSet createPictureSet();
    /// The set must not be in use. Without a sampler it gets one for pictures without smaller levels.
    void pointPictureSet(VkDescriptorSet set, VkImageView view, VkSampler sampler = nullptr);
    /// They run before those of the next frame.
    VkCommandBuffer uploadCommands();
    /// The function is called when the graphics chip has finished the next frame.
    void retire(std::function<void()> destroy);

    VkRenderPass renderPass() const;
    VkSampleCountFlagBits samples() const;
    VkFormat stencilFormat() const;

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
        Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i & dimensions, const Rml::String & source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void EnableClipMask(bool enable) override;
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
        Rml::Vector2f translation) override;
    void SetTransform(const Rml::Matrix4f * transform) override;
    Rml::CompiledShaderHandle CompileShader(const Rml::String & name, const Rml::Dictionary & parameters) override;
    void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry,
        Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseShader(Rml::CompiledShaderHandle shader) override;
    Rml::LayerHandle PushLayer() override;
    Rml::CompiledFilterHandle CompileFilter(const Rml::String & name, const Rml::Dictionary & parameters) override;
private:
    enum Pipeline
    {
        COLOUR,
        TEXTURE,
        GRADIENT,
        MARKED_TEXTURE,
        MASK_REPLACE,
        MASK_ADD,
        PIPELINE_COUNT
    };
    using Pipelines = std::array<OwnedPipeline, PIPELINE_COUNT>;
    struct Set
    {
        VkDescriptorSet set = nullptr;
        VkDescriptorPool pool = nullptr;
    };
    struct Geometry;
    struct Shader;
    struct Texture;
    struct Garbage
    {
        uint64_t number;
        std::function<void()> destroy;
    };
    struct Upload
    {
        uint64_t number;
        VkCommandBuffer commands;
    };

    void chooseStencilFormat();
    void createLayouts();
    void createRenderPass();
    Pipelines createPipelines(const std::optional<ColourMatrix> & matrix);
    void draw(const Geometry & geometry, Rml::Vector2f translation, Pipeline pipeline, VkDescriptorSet set);
    void applyStencil();
    Set createSet(VkDescriptorType type);
    void collectGarbage(uint64_t finished);
    /// RmlUi cannot pass exceptions through.
    template <typename Function>
    auto guarded(Function function) -> decltype(function());

    Device & m_device;
    VkFormat m_format;
    VkSampleCountFlagBits m_samples = VK_SAMPLE_COUNT_4_BIT;
    VkFormat m_stencil_format = VK_FORMAT_UNDEFINED;
    std::optional<std::string> m_failure;

    OwnedRenderPass m_render_pass;
    OwnedSetLayout m_image_layout;
    OwnedSetLayout m_buffer_layout;
    OwnedPipelineLayout m_image_pipeline_layout;
    OwnedPipelineLayout m_buffer_pipeline_layout;
    Pipelines m_pipelines;
    Pipelines m_converting; /// empty when there is nothing to convert
    const Pipelines * m_used = &m_pipelines;
    OwnedSampler m_repeating;
    OwnedSampler m_clamping;
    std::vector<OwnedDescriptorPool> m_pools;

    OwnedCommandPool m_upload_pool;
    VkCommandBuffer m_uploads = nullptr;
    std::vector<Upload> m_used_uploads;
    std::deque<Garbage> m_garbage;
    std::vector<std::function<void()>> m_fresh_garbage;

    VkCommandBuffer m_commands = nullptr;
    VkExtent2D m_size{};
    Rml::Matrix4f m_projection;
    Rml::Matrix4f m_transform;
    bool m_mask_enabled = false;
    uint32_t m_mask_value = 1;
    int m_bound = -1;
};
}
