#include "rhi/device/rhi_factory.hpp"
#include "vulkan/vulkan.hpp"

#include <cassert>
#include <stdexcept>

namespace rhi {

vk::raii::ImageView RhiFactory::createImageView(const VmaImage& image,
                                                const ImageViewDesc& desc) const {
    assert(physicalDevice_ && device_);
    vk::ImageViewCreateInfo viewInfo{};
    viewInfo.setImage(image.getHandle())
            .setFormat(desc.format)
            .setViewType(desc.viewType)
            .setSubresourceRange({desc.aspect, desc.baseMipLevel, desc.mipLevels,
                                  desc.baseArrayLayer, desc.layerCount});
    return vk::raii::ImageView(*device_, viewInfo);
}

vk::raii::ImageView RhiFactory::createImageView(const VmaImage& image,
                                                vk::Format format,
                                                vk::ImageAspectFlags aspectFlags,
                                                uint32_t mipLevels) const {
    ImageViewDesc desc{};
    desc.format    = format;
    desc.aspect    = aspectFlags;
    desc.mipLevels = mipLevels;
    return createImageView(image, desc);
}

void RhiFactory::copyBufferToImage(vk::raii::CommandBuffer& cmd,
                                   const VmaBuffer& buffer,
                                   const VmaImage& image,
                                   uint32_t width,
                                   uint32_t height,
                                   uint32_t baseArrayLayer,
                                   uint32_t layerCount) const {
    assert(physicalDevice_ && device_);
    vk::BufferImageCopy region;
    vk::ImageSubresourceLayers subresource;
    subresource.setAspectMask(vk::ImageAspectFlagBits::eColor)
               .setBaseArrayLayer(baseArrayLayer)
               .setLayerCount(layerCount)
               .setMipLevel(0);
    region.setBufferOffset(0).setBufferImageHeight(0).setBufferRowLength(0)
          .setImageOffset({0, 0, 0})
          .setImageExtent({width, height, 1})
          .setImageSubresource(subresource);

    cmd.copyBufferToImage(buffer.getHandle(), image.getHandle(),
                          vk::ImageLayout::eTransferDstOptimal, region);
}

void RhiFactory::imageBarrier(vk::raii::CommandBuffer& cmd,
                              vk::Image image,
                              vk::ImageLayout oldLayout,
                              vk::ImageLayout newLayout,
                              vk::AccessFlags2 srcAccess,
                              vk::AccessFlags2 dstAccess,
                              vk::PipelineStageFlags2 srcStage,
                              vk::PipelineStageFlags2 dstStage,
                              vk::ImageAspectFlags aspect,
                              uint32_t layerCount,
                              uint32_t baseMip, uint32_t mipCount) const {
    vk::ImageMemoryBarrier2 barrier{};
    vk::ImageSubresourceRange range{};
    range.setAspectMask(aspect)
         .setBaseMipLevel(baseMip)
         .setLevelCount(mipCount)
         .setBaseArrayLayer(0)
         .setLayerCount(layerCount);
    barrier.setSrcStageMask(srcStage)
           .setSrcAccessMask(srcAccess)
           .setDstStageMask(dstStage)
           .setDstAccessMask(dstAccess)
           .setOldLayout(oldLayout)
           .setNewLayout(newLayout)
           .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
           .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
           .setImage(image)
           .setSubresourceRange(range);

    vk::DependencyInfo dependency{};
    dependency.setDependencyFlags({})
              .setImageMemoryBarriers(barrier);
    cmd.pipelineBarrier2(dependency);
}

void RhiFactory::bufferBarrier(vk::raii::CommandBuffer& cmd,
                               vk::Buffer buffer,
                               vk::AccessFlags2 srcAccess,
                               vk::AccessFlags2 dstAccess,
                               vk::PipelineStageFlags2 srcStage,
                               vk::PipelineStageFlags2 dstStage) const {
    vk::BufferMemoryBarrier2 barrier{};
    barrier.setSrcStageMask(srcStage)
           .setSrcAccessMask(srcAccess)
           .setDstStageMask(dstStage)
           .setDstAccessMask(dstAccess)
           .setSrcQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
           .setDstQueueFamilyIndex(VK_QUEUE_FAMILY_IGNORED)
           .setBuffer(buffer)
           .setOffset(0)
           .setSize(VK_WHOLE_SIZE);
    
    vk::DependencyInfo dependency{};
    dependency.setDependencyFlags({})
              .setBufferMemoryBarriers(barrier);
    cmd.pipelineBarrier2(dependency);

}

void RhiFactory::transitionImageLayout(vk::raii::CommandBuffer& cmd,
                                       const VmaImage& image,
                                       vk::ImageLayout oldLayout,
                                       vk::ImageLayout newLayout,
                                       uint32_t mipLevels,
                                       uint32_t layerCount) const {
    assert(physicalDevice_ && device_);
    vk::ImageMemoryBarrier barrier;
    vk::ImageSubresourceRange subresourceRange;
    subresourceRange.setAspectMask(vk::ImageAspectFlagBits::eColor)
                    .setLayerCount(layerCount)
                    .setLevelCount(mipLevels);
    barrier.setOldLayout(oldLayout).setNewLayout(newLayout)
           .setSrcQueueFamilyIndex(vk::QueueFamilyIgnored)
           .setDstQueueFamilyIndex(vk::QueueFamilyIgnored)
           .setImage(image.getHandle())
           .setSubresourceRange(subresourceRange);

    vk::PipelineStageFlags sourceStage;
    vk::PipelineStageFlags destinationStage;
    if (oldLayout == vk::ImageLayout::eUndefined &&
        newLayout == vk::ImageLayout::eTransferDstOptimal) {
        barrier.srcAccessMask = {};
        barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;
        sourceStage      = vk::PipelineStageFlagBits::eTopOfPipe;
        destinationStage = vk::PipelineStageFlagBits::eTransfer;
    } else if (oldLayout == vk::ImageLayout::eTransferDstOptimal &&
               newLayout == vk::ImageLayout::eShaderReadOnlyOptimal) {
        barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
        barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
        sourceStage      = vk::PipelineStageFlagBits::eTransfer;
        destinationStage = vk::PipelineStageFlagBits::eFragmentShader |
                           vk::PipelineStageFlagBits::eComputeShader;
    } else {
        throw std::invalid_argument("unsupported layout transition!");
    }
    cmd.pipelineBarrier(sourceStage, destinationStage, {}, {}, nullptr, barrier);
}

vk::Format RhiFactory::findSupportedFormat(std::span<const vk::Format> candidates,
                                           vk::ImageTiling tiling,
                                           vk::FormatFeatureFlags features) const {
    assert(physicalDevice_ && device_);
    for (const auto format : candidates) {
        const vk::FormatProperties props = physicalDevice_->getFormatProperties(format);
        if (tiling == vk::ImageTiling::eLinear &&
            (props.linearTilingFeatures & features) == features) {
            return format;
        }
        if (tiling == vk::ImageTiling::eOptimal &&
            (props.optimalTilingFeatures & features) == features) {
            return format;
        }
    }
    throw std::runtime_error("failed to find supported format!");
}

}  // namespace rhi
