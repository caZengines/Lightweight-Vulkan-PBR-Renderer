#include "render/renderer/renderer.hpp"

#include "platform/log.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/pass/ui_overlay.hpp"
#include "render/post_process/tonemap_pass.hpp"
#include "render/renderer/renderer_descriptors.hpp"
#include "rhi/command/command_pool.hpp"

#include <stdexcept>
#include <utility>

namespace render {

Renderer::Renderer(Dependencies deps)
    : context_(deps.context), alloc_(deps.alloc), factory_(deps.factory),
      descriptors_(deps.descriptors), overlay_(deps.overlay),
      scheduler_(context_, deps.surface, deps.graphicsPool.queue(), frames_),
      pipelines_(context_, deps.shaders, std::move(deps.programs), descriptors_.layouts()),
      recorder_(factory_) {
    const auto& main = *descriptors_.layouts().main;
    frames_.init(context_.device, deps.graphicsPool, alloc_, descriptors_.allocator(),
                 main.bySetIndex[0], main.bindingTables[0]);
}

Renderer::~Renderer() {
    try {
        context_.device.waitIdle();
    } catch (const vk::SystemError& error) {
        platform::LogLocator::get().write(platform::LogLevel::Error, error.what());
    }
}

void Renderer::ensureTargets(vk::Extent2D framebuffer, const DisplaySettings& display) {
    const bool rebuild = scheduler_.needsRebuild(framebuffer, display.preferredPresentMode);
    if (!rebuild && attachments_ && attachments_->target().samples == display.msaaSamples) return;

    if (attachments_) {
        context_.device.waitIdle();
        attachments_.reset();
    }
    if (rebuild) scheduler_.rebuild(framebuffer, display.preferredPresentMode);
    const auto& swapchain = scheduler_.swapchain();
    attachments_.emplace(alloc_, factory_, swapchain.getExtent(), display.msaaSamples);
    descriptors_.bindScene(attachments_->target());
    pipelines_.setSceneTarget(attachments_->target());
    if (rebuild && overlay_) {
        overlay_->resetTarget(swapchain.getSurfaceFormat().format, swapchain.imageCount());
    }
}

std::optional<vk::Extent2D> Renderer::beginFrame(vk::Extent2D framebuffer,
                                                 const DisplaySettings& display) {
    if (scheduler_.active()) throw std::logic_error("Previous frame is still active");
    if (!framebuffer.width || !framebuffer.height) return std::nullopt;
    ensureTargets(framebuffer, display);
    if (!scheduler_.acquire(display.targetFPS)) return std::nullopt;
    return attachments_->target().extent;
}

void Renderer::renderFrame(const FrameInput& input, std::span<const RenderItem> items) {
    if (!scheduler_.active()) throw std::logic_error("No acquired frame");
    const auto slot = scheduler_.slot();
    frames_.update(slot, input);
    const auto& scene = attachments_->target();
    const auto present = scheduler_.presentTarget();
    auto& cmd = frames_.commandBuffer(slot);
    const PassContext pass{cmd, scene, present, frames_.descriptorSet(slot)};

    auto raster = rasterQueue_.prepare(items, input, pipelines_);
    TonemapPassInput tonemap{
        .pipeline = pipelines_.tonemap(present.format),
        .hdrSet = descriptors_.tonemapSet(slot),
        .exposure = input.exposure,
    };

    recorder_.begin(cmd, scene, present);
    RasterPass{raster}.record(pass);
    recorder_.prepareSceneForSampling(cmd, scene);
    TonemapPass{tonemap}.record(pass);
    if (overlay_) recorder_.drawOverlay(pass, *overlay_);
    recorder_.end(cmd, present);
    scheduler_.submit();
}

}  // namespace render
