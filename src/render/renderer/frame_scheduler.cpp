#include "render/renderer/frame_scheduler.hpp"

#include "render/frame/frame_resources.hpp"

#include <array>
#include <stdexcept>

namespace render {

FrameScheduler::FrameScheduler(RenderContext& context, const vk::raii::SurfaceKHR& surface,
                               vk::raii::Queue& queue, FrameResources& frames)
    : context_(context), surface_(surface), queue_(queue), frames_(frames) {}

bool FrameScheduler::needsRebuild(vk::Extent2D framebuffer, vk::PresentModeKHR preferred) const {
    return !swapchain_ || outOfDate_ || framebuffer_ != framebuffer || preferred_ != preferred;
}

void FrameScheduler::rebuild(vk::Extent2D framebuffer, vk::PresentModeKHR preferred) {
    swapchain_.emplace(context_, surface_, framebuffer, rhi::SwapchainSettings{preferred});
    framebuffer_ = framebuffer;
    preferred_ = preferred;
    slot_ = 0;
    outOfDate_ = false;
    pacer_.reset(*swapchain_);
    frames_.recreateSync(swapchain_->imageCount());
}

bool FrameScheduler::acquire(double targetFPS) {
    const auto result = context_.device.waitForFences(*frames_.inFlightFence(slot_), vk::True, UINT64_MAX);
    if (result != vk::Result::eSuccess) throw std::runtime_error("Frame fence wait failed");

    timing_ = pacer_.wait(targetFPS);
    const auto [status, index] = swapchain_->swapChain().acquireNextImage(
        UINT64_MAX, *frames_.presentComplete(slot_), nullptr);
    if (status == vk::Result::eErrorOutOfDateKHR) {
        outOfDate_ = true;
        return false;
    }
    if (status != vk::Result::eSuccess && status != vk::Result::eSuboptimalKHR) {
        throw std::runtime_error("Swapchain acquire failed");
    }
    outOfDate_ = status == vk::Result::eSuboptimalKHR;
    imageIndex_ = index;
    frames_.commandBuffer(slot_).reset();
    return true;
}

PresentTarget FrameScheduler::presentTarget() const {
    const auto index = imageIndex_.value();
    return PresentTarget{
        .image = swapchain_->image(index),
        .view = swapchain_->view(index),
        .extent = swapchain_->getExtent(),
        .format = swapchain_->getSurfaceFormat().format,
    };
}

void FrameScheduler::submit() {
    const uint32_t index = imageIndex_.value();
    const std::array signals{*frames_.renderTimeline(), *frames_.presentWait(index)};
    const std::array<uint64_t, 2> values{frames_.nextSignalValue(), 0};
    vk::TimelineSemaphoreSubmitInfo timeline{};
    timeline.setSignalSemaphoreValues(values);
    constexpr vk::PipelineStageFlags waitStage = vk::PipelineStageFlagBits::eColorAttachmentOutput;
    vk::SubmitInfo submit{};
    submit.setWaitSemaphores(*frames_.presentComplete(slot_))
          .setWaitDstStageMask(waitStage)
          .setCommandBuffers(*frames_.commandBuffer(slot_))
          .setSignalSemaphores(signals)
          .setPNext(&timeline);

    // A skipped acquire must leave the fence signalled for the next attempt.
    const auto& fence = frames_.inFlightFence(slot_);
    context_.device.resetFences(*fence);
    queue_.submit(submit, *fence);

    vk::PresentInfoKHR present{};
    present.setWaitSemaphores(*frames_.presentWait(index))
           .setSwapchains(*swapchain_->swapChain())
           .setImageIndices(index);
    vk::PresentTimingsInfoEXT timings{};
    if (timing_) {
        timings.setSwapchainCount(1).setPTimingInfos(&*timing_);
        present.setPNext(&timings);
    }
    const auto result = queue_.presentKHR(present);
    imageIndex_.reset();
    if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR) {
        outOfDate_ = true;
    } else if (result != vk::Result::eSuccess) {
        throw std::runtime_error("Swapchain present failed");
    }
    slot_ = (slot_ + 1) % kMaxFramesInFlight;
}

}  // namespace render
