#pragma once

#include "render/frame/render_target.hpp"
#include "render/renderer/frame_pacer.hpp"
#include "rhi/present/swapchain.hpp"

namespace render {

class FrameResources;

// Owns the swapchain and the acquire/submit state. All references outlive the scheduler.
class FrameScheduler final {
public:
    FrameScheduler(RenderContext& context, const vk::raii::SurfaceKHR& surface,
                   vk::raii::Queue& queue, FrameResources& frames);

    [[nodiscard]] bool needsRebuild(vk::Extent2D framebuffer, vk::PresentModeKHR preferred) const;
    // Requires an idle device. Resets the frame slot and per-image synchronization together.
    void rebuild(vk::Extent2D framebuffer, vk::PresentModeKHR preferred);
    [[nodiscard]] const rhi::Swapchain& swapchain() const { return swapchain_.value(); }

    [[nodiscard]] bool acquire(double targetFPS);
    [[nodiscard]] bool active() const noexcept { return imageIndex_.has_value(); }
    [[nodiscard]] uint32_t slot() const noexcept { return slot_; }
    [[nodiscard]] PresentTarget presentTarget() const;
    void submit();

private:
    RenderContext& context_;
    const vk::raii::SurfaceKHR& surface_;
    vk::raii::Queue& queue_;
    FrameResources& frames_;
    std::optional<rhi::Swapchain> swapchain_;
    vk::Extent2D framebuffer_{};
    vk::PresentModeKHR preferred_ = vk::PresentModeKHR::eFifo;
    bool outOfDate_ = false;
    uint32_t slot_ = 0;
    std::optional<uint32_t> imageIndex_;
    FramePacer pacer_;
    std::optional<vk::PresentTimingInfoEXT> timing_;
};

}  // namespace render
