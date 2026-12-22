#pragma once

#include <cstdint>
#include <vector>


#include <vulkan/vulkan_raii.hpp>


namespace platform {
class Window;
}  // namespace platform

struct RenderContext;

namespace rhi {

// What the *surface* (not just the physical device) can actually do with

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
                       platform::Window& window,
                       const SwapchainSettings& settings);

    void recreateSwapChain(const vk::raii::SurfaceKHR& surface, platform::Window& window);
    void cleanupSwapChain();

    ~Swapchain() = default;

    struct Images {
        std::vector<vk::Image>           images;
        std::vector<vk::raii::ImageView> views;
    } Image_;

    [[nodiscard]] vk::Extent2D              getExtent()        const { return extent_; }
    [[nodiscard]] vk::SurfaceFormatKHR      getSurfaceFormat() const { return surfaceFormat_; }
    [[nodiscard]] vk::raii::SwapchainKHR&   swapChain()              { return swapChain_; }

    // Present-timing capabilities of the surface this swapchain was built on.
    // Queried once per swapchain creation.
    [[nodiscard]] const SurfaceTimingCapabilities& timingCapabilities() const {
        return timingCaps_;
    }

private:
    using Capabilities = vk::SurfaceCapabilitiesKHR;

    static vk::Extent2D         chooseExtent(const Capabilities&, platform::Window&);
    static uint32_t             chooseMinImageCount(const Capabilities&);
    static vk::SurfaceFormatKHR chooseFormat(const std::vector<vk::SurfaceFormatKHR>&);
    static vk::PresentModeKHR   choosePresentMode(std::vector<vk::PresentModeKHR> const& available,
                                               vk::PresentModeKHR preferred);

    void createSwapChain(const vk::raii::SurfaceKHR& surface, platform::Window& window);
    void querySurfaceTimingCapabilities(const vk::raii::SurfaceKHR& surface);
    void createImageViews();

    RenderContext&          rct_;
    SwapchainSettings       settings_;

    vk::raii::SwapchainKHR  swapChain_     = nullptr;
    vk::SurfaceFormatKHR    surfaceFormat_{};
    vk::Extent2D            extent_{};

    SurfaceTimingCapabilities timingCaps_{};
};

}  // namespace rhi
