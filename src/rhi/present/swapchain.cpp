#include "rhi/present/swapchain.hpp"
#include "vulkan/vulkan.hpp"

#include <algorithm>
#include <cassert>
#include <limits>


#include <vulkan/vulkan_raii.hpp>

#include "rhi/device/render_context.hpp"

namespace rhi {

Swapchain::Swapchain(RenderContext& rct,
                     const vk::raii::SurfaceKHR& surface,
                     vk::Extent2D framebuffer,
                     const SwapchainSettings& settings)
    : rct_(rct) {
    const vk::SurfaceCapabilitiesKHR caps = rct_.physicalDevice.getSurfaceCapabilitiesKHR(*surface);
    extent_                 = chooseExtent(caps, framebuffer);
    const uint32_t minCount = chooseMinImageCount(caps);

    const auto availableFormats   = rct_.physicalDevice.getSurfaceFormatsKHR(*surface);
    surfaceFormat_                = chooseFormat(availableFormats);

    const auto availablePresent   = rct_.physicalDevice.getSurfacePresentModesKHR(*surface);
    const vk::PresentModeKHR presentMode =
        choosePresentMode(availablePresent, settings.preferredPresentMode);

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
    images_ = swapChain_.getImages();
    createImageViews(rct_.device);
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

vk::Extent2D Swapchain::chooseExtent(const Capabilities& caps, vk::Extent2D framebuffer) {
    if (caps.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
        return caps.currentExtent;
    }
    return {
        std::clamp(framebuffer.width, caps.minImageExtent.width, caps.maxImageExtent.width),
        std::clamp(framebuffer.height, caps.minImageExtent.height, caps.maxImageExtent.height),
    };
}

void Swapchain::createImageViews(const vk::raii::Device& device) {
    assert(views_.empty());
    views_.reserve(images_.size());
    for (const auto image : images_) {
        vk::ImageViewCreateInfo viewInfo{};
        viewInfo.setImage(image)
                .setFormat(surfaceFormat_.format)
                .setViewType(vk::ImageViewType::e2D)
                .setSubresourceRange({vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1});
        views_.emplace_back(device, viewInfo);
    }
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
