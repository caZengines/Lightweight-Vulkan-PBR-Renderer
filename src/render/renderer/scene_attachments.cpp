#include "render/renderer/scene_attachments.hpp"

#include "rhi/device/rhi_factory.hpp"

#include <array>

namespace render {

vk::SampleCountFlagBits chooseSceneSamples(const vk::raii::PhysicalDevice& device,
                                          uint32_t requested) {
    const auto limits = device.getProperties().limits;
    const auto supported = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts;
    for (const uint32_t count : {64u, 32u, 16u, 8u, 4u, 2u}) {
        const auto samples = static_cast<vk::SampleCountFlagBits>(count);
        if (requested >= count && (supported & samples)) return samples;
    }
    return vk::SampleCountFlagBits::e1;
}

SceneAttachments::SceneAttachments(VmaAllocator alloc, const rhi::RhiFactory& factory,
                                   vk::Extent2D extent, vk::SampleCountFlagBits samples) {
    constexpr auto colorFormat = vk::Format::eR16G16B16A16Sfloat;
    constexpr std::array depthCandidates{
        vk::Format::eD32Sfloat, vk::Format::eD32SfloatS8Uint, vk::Format::eD24UnormS8Uint};
    const auto depthFormat = factory.findSupportedFormat(
        depthCandidates, vk::ImageTiling::eOptimal, vk::FormatFeatureFlagBits::eDepthStencilAttachment);

    const auto makeImage = [&](vk::Format format, vk::SampleCountFlagBits count,
                               vk::ImageUsageFlags usage) {
        vk::ImageCreateInfo info{};
        info.setImageType(vk::ImageType::e2D)
            .setExtent({extent.width, extent.height, 1})
            .setFormat(format)
            .setMipLevels(1)
            .setArrayLayers(1)
            .setSamples(count)
            .setTiling(vk::ImageTiling::eOptimal)
            .setUsage(usage);
        VmaAllocationCreateInfo allocation{};
        allocation.usage = VMA_MEMORY_USAGE_GPU_ONLY;
        return rhi::VmaImage(alloc, static_cast<const VkImageCreateInfo&>(info), allocation);
    };

    using Usage = vk::ImageUsageFlagBits;
    const bool multisampled = samples != vk::SampleCountFlagBits::e1;
    color_ = makeImage(colorFormat, samples, Usage::eColorAttachment |
                       (multisampled ? Usage::eTransientAttachment : Usage::eSampled));
    colorView_ = factory.createImageView(color_, colorFormat, vk::ImageAspectFlagBits::eColor);
    depth_ = makeImage(depthFormat, samples, Usage::eDepthStencilAttachment);
    depthView_ = factory.createImageView(depth_, depthFormat, vk::ImageAspectFlagBits::eDepth);
    if (multisampled) {
        resolve_ = makeImage(colorFormat, vk::SampleCountFlagBits::e1,
                             Usage::eColorAttachment | Usage::eSampled);
        resolveView_ = factory.createImageView(resolve_, colorFormat, vk::ImageAspectFlagBits::eColor);
    }
    target_ = SceneTarget{
        .colorImage = color_.getHandle(),
        .colorView = *colorView_,
        .resolveImage = resolve_.getHandle(),
        .resolveView = *resolveView_,
        .depthImage = depth_.getHandle(),
        .depthView = *depthView_,
        .extent = extent,
        .colorFormat = colorFormat,
        .depthFormat = depthFormat,
        .samples = samples,
    };
}

}  // namespace render
