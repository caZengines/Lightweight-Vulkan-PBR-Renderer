#pragma once

#include "render/frame/frame_resources.hpp"
#include "render/pass/command_recorder.hpp"
#include "render/renderer/frame_scheduler.hpp"
#include "render/renderer/raster_queue.hpp"
#include "render/renderer/renderer_pipelines.hpp"
#include "render/renderer/scene_attachments.hpp"

#include <optional>
#include <span>

namespace render {

class RendererDescriptors;

// Owns the frame loop. Referenced services, the surface and the optional overlay
// must outlive the renderer. Destruction drains pending GPU work before teardown.
class Renderer final {
public:
    struct Dependencies {
        RenderContext context;
        VmaAllocator alloc;
        RendererDescriptors& descriptors;
        const resource::ShaderLibrary& shaders;
        rhi::CommandPool& graphicsPool;
        const vk::raii::SurfaceKHR& surface;
        ShaderPrograms programs;
        const rhi::RhiFactory& factory;
        UiOverlay* overlay = nullptr;
    };

    explicit Renderer(Dependencies deps);
    ~Renderer();

    // Build camera data and UI only after acquisition. A successful begin must
    // be paired with one renderFrame. The returned extent is the actual target size.
    [[nodiscard]] std::optional<vk::Extent2D> beginFrame(vk::Extent2D framebuffer,
                                                        const DisplaySettings& display);
    void renderFrame(const FrameInput& input, std::span<const RenderItem> items);

private:
    void ensureTargets(vk::Extent2D framebuffer, const DisplaySettings& display);

    RenderContext context_;
    VmaAllocator alloc_;
    const rhi::RhiFactory& factory_;
    RendererDescriptors& descriptors_;
    UiOverlay* overlay_;

    FrameResources frames_;
    FrameScheduler scheduler_;
    std::optional<SceneAttachments> attachments_;
    RendererPipelines pipelines_;
    RasterQueue rasterQueue_;
    CommandRecorder recorder_;
};

}  // namespace render
