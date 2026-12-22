#include "rhi/present/swapchain.hpp"
#include "vulkan/vulkan.hpp"

#include <algorithm>
#include <cassert>
#include <limits>


#include <vulkan/vulkan_raii.hpp>

#include "platform/window.hpp"
#include "rhi/device/render_context.hpp"

namespace rhi {

Swapchain::Swapchain(RenderContext& rct,
                     const vk::raii::SurfaceKHR& surface,
                     platform::Window& window,
                     const SwapchainSettings& settings)
    : rct_(rct),
      settings_(settings) {
    createSwapChain(surface, window);
    createImageViews();
}

void Swapchain::createSwapChain(const vk::raii::SurfaceKHR& surface, platform::Window& window) {
    const vk::SurfaceCapabilitiesKHR caps = rct_.physicalDevice.getSurfaceCapabilitiesKHR(*surface);
    extent_                 = chooseExtent(caps, window);
    const uint32_t minCount = chooseMinImageCount(caps);

    const auto availableFormats   = rct_.physicalDevice.getSurfaceFormatsKHR(*surface);
    surfaceFormat_                = chooseFormat(availableFormats);

    const auto availablePresent   = rct_.physicalDevice.getSurfacePresentModesKHR(*surface);
    const vk::PresentModeKHR presentMode =
        choosePresentMode(availablePresent, settings_.preferredPresentMode);

    querySurfaceTimingCapabilities(surface);

    vk::SwapchainCreateInfoKHR ci{};
    ci.setSurface(*surface)
      .setMinImageCount(minCount)
      .setImageFormat(surfaceFormat_.format)
      .setImageColorSpace(surfaceFormat_.colorSpace)
      .setImageExtent(extent_)
      .setImageArrayLayers(1)
      .setImageUsage(vk::ImageUsageFlagBits::eColorAttachment)
      .setImageSharingMode(vk::SharingMode::eExclusive)
      .setPreTransform(caps.currentTransform)
      .setCompositeAlpha(vk::CompositeAlphaFlagBitsKHR::eOpaque)
      .setPresentMode(presentMode)
      .setClipped(true)
      .setOldSwapchain(nullptr);
    // Timing queries and present-at-* requests only exist on a swapchain that
    // opted in
    if (timingCaps_.presentTimingSupported) {
        ci.setFlags(vk::SwapchainCreateFlagBitsKHR::ePresentTimingEXT);
    }

    swapChain_    = vk::raii::SwapchainKHR(rct_.device, ci);
    Image_.images = swapChain_.getImages();
}

// Device features (VkPhysicalDevicePresentTimingFeaturesEXT) only say the
// implementation *could* do present timing. Whether this particular
// VkSurfaceKHR can is a separate question: on Windows the desktop compositor
// may not cooperate even though the GPU does. 
void Swapchain::querySurfaceTimingCapabilities(const vk::raii::SurfaceKHR& surface) {
    vk::PhysicalDeviceSurfaceInfo2KHR surfaceInfo{};
    surfaceInfo.setSurface(*surface);

    const vk::StructureChain<vk::SurfaceCapabilities2KHR,
                             vk::PresentTimingSurfaceCapabilitiesEXT>
        chain = rct_.physicalDevice
                    .getSurfaceCapabilities2KHR<vk::SurfaceCapabilities2KHR,
                                                vk::PresentTimingSurfaceCapabilitiesEXT>(surfaceInfo);

    const auto& caps = chain.get<vk::PresentTimingSurfaceCapabilitiesEXT>();
    timingCaps_.queried                      = true;
    timingCaps_.presentTimingSupported       = caps.presentTimingSupported == vk::True;
    timingCaps_.presentAtAbsoluteTimeSupport = caps.presentAtAbsoluteTimeSupported == vk::True;
    timingCaps_.presentAtRelativeTimeSupport = caps.presentAtRelativeTimeSupported == vk::True;
    timingCaps_.presentStageQueries          = caps.presentStageQueries;
}

vk::Extent2D Swapchain::chooseExtent(const Capabilities& caps, platform::Window& window) {
    if (caps.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
        return caps.currentExtent;
    }
    const int w = static_cast<int>(window.framebufferWidth());
    const int h = static_cast<int>(window.framebufferHeight());
    return {
        std::clamp<uint32_t>(static_cast<uint32_t>(w), caps.minImageExtent.width,
                                  caps.maxImageExtent.width),
        std::clamp<uint32_t>(static_cast<uint32_t>(h), caps.minImageExtent.height,
                                  caps.maxImageExtent.height),
    };
}

void Swapchain::createImageViews() {
    assert(Image_.views.empty());
    Image_.views.reserve(Image_.images.size());
    for (const auto image : Image_.images) {
        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.setImage(image)
                .setFormat(surfaceFormat_.format)
                .setViewType(vk::ImageViewType::e2D)
                .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});
        Image_.views.emplace_back(rct_.device, viewInfo);
    }
}

void Swapchain::recreateSwapChain(const vk::raii::SurfaceKHR& surface, platform::Window& window) {
    // Minimized-window parking loop.
    int w = static_cast<int>(window.framebufferWidth());
    int h = static_cast<int>(window.framebufferHeight());
    while (w == 0 && h == 0) {
        window.waitEvents();
        w = static_cast<int>(window.framebufferWidth());
        h = static_cast<int>(window.framebufferHeight());
    }

    rct_.device.waitIdle();
    cleanupSwapChain();
    createSwapChain(surface, window);
    createImageViews();
}

void Swapchain::cleanupSwapChain() {
    Image_.views.clear();
    swapChain_ = nullptr;
}

uint32_t Swapchain::chooseMinImageCount(const Capabilities& caps) {
    uint32_t count = std::max(3u, caps.minImageCount);
    if (caps.maxImageCount > 0 && caps.maxImageCount < count) {
        count = caps.maxImageCount;
    }
    return count;
}

vk::SurfaceFormatKHR Swapchain::chooseFormat(const std::vector<vk::SurfaceFormatKHR>& available) {
    const auto it = std::ranges::find_if(available, [](const auto& f) {
        return f.format == vk::Format::eB8G8R8A8Srgb &&
               f.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear;
    });
    return it != available.end() ? *it : available.front();
}

vk::PresentModeKHR Swapchain::choosePresentMode(std::vector<vk::PresentModeKHR> const& available,
                                                vk::PresentModeKHR preferred) {
    if (std::ranges::find(available, preferred) != available.end()) {
        return preferred;
    }
    return vk::PresentModeKHR::eFifo;  // universally supported fallback
}

}  // namespace rhi
