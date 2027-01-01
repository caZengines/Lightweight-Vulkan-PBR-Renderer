#pragma once

#include <cstdint>
#include <vector>

#include "rhi/device/render_context.hpp"

namespace rhi {

// Surface support may differ from the device feature flags.
struct SurfaceTimingCapabilities {
    bool                       queried                      = false;
    bool                       presentTimingSupported       = false;
    bool                       presentAtAbsoluteTimeSupport = false;
    bool                       presentAtRelativeTimeSupport = false;
    vk::PresentStageFlagsEXT   presentStageQueries          = {};
};

// Presentation preferences applied when a swapchain is created.
struct SwapchainSettings {
    vk::PresentModeKHR preferredPresentMode = vk::PresentModeKHR::eFifo;
};

// Presentation swapchain and its image views.
// Owns only presentable surface resources; scene color/depth attachments and
// their pipeline-dependent formats are owned by the render layer.
class Swapchain final {
public:
    explicit Swapchain(RenderContext& rct,
                       const vk::raii::SurfaceKHR& surface,
                       vk::Extent2D framebuffer,
                       const SwapchainSettings& settings);

    [[nodiscard]] uint32_t imageCount() const noexcept { return static_cast<uint32_t>(images_.size()); }
    [[nodiscard]] vk::Image image(uint32_t index) const { return images_.at(index); }
    [[nodiscard]] vk::ImageView view(uint32_t index) const { return *views_.at(index); }
    [[nodiscard]] vk::Extent2D              getExtent()        const { return extent_; }
    [[nodiscard]] vk::SurfaceFormatKHR      getSurfaceFormat() const { return surfaceFormat_; }
    [[nodiscard]] const vk::raii::SwapchainKHR& swapChain() const { return swapChain_; }

    // Present-timing capabilities of the surface this swapchain was built on.
    // Queried once per swapchain creation.
    [[nodiscard]] const SurfaceTimingCapabilities& timingCapabilities() const {
        return timingCaps_;
    }

private:
    using Capabilities = vk::SurfaceCapabilitiesKHR;

    static vk::Extent2D         chooseExtent(const Capabilities&, vk::Extent2D);
    static uint32_t             chooseMinImageCount(const Capabilities&);
    static vk::SurfaceFormatKHR chooseFormat(const std::vector<vk::SurfaceFormatKHR>&);
    static vk::PresentModeKHR   choosePresentMode(std::vector<vk::PresentModeKHR> const& available,
                                               vk::PresentModeKHR preferred);

    void querySurfaceTimingCapabilities(const vk::raii::SurfaceKHR& surface);
    void createImageViews(const vk::raii::Device& device);

    RenderContext rct_;
    vk::raii::SwapchainKHR  swapChain_     = nullptr;
    vk::SurfaceFormatKHR    surfaceFormat_{};
    vk::Extent2D            extent_{};

    SurfaceTimingCapabilities timingCaps_{};

    // Destroy the views before their swapchain.
    std::vector<vk::Image> images_;
    std::vector<vk::raii::ImageView> views_;
};

}  // namespace rhi
