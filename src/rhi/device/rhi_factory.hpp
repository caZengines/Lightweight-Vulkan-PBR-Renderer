#pragma once

#include <cstdint>
#include <span>


#include <vulkan/vulkan_raii.hpp>
#include "rhi/memory/vma_allocator.hpp"

namespace rhi {

// Describes an image view over all or a subrange of an image's layers.
struct ImageViewDesc {
    vk::Format             format = vk::Format::eUndefined;
    vk::ImageViewType      viewType = vk::ImageViewType::e2D;
    vk::ImageAspectFlags   aspect = vk::ImageAspectFlagBits::eColor;
    uint32_t               baseMipLevel = 0;
    uint32_t               mipLevels = 1;
    uint32_t               baseArrayLayer = 0;
    uint32_t               layerCount = 1;
};

// Stateless GPU helper operations shared by the resource and render layers.
//
// The composition root constructs exactly one RhiFactory and threads it down
// explicitly (GPP Service Locator: prefer injection over reachable globals).
// Format selection and image barriers live here.
class RhiFactory {
public:
    RhiFactory(vk::raii::PhysicalDevice& physicalDevice,
               vk::raii::Device& device) noexcept
        : physicalDevice_(&physicalDevice), device_(&device) {}

    [[nodiscard("creating a view and dropping it is always a bug")]]
    vk::raii::ImageView createImageView(const VmaImage& image,
                                        const ImageViewDesc& desc) const;

    // Convenience overload for single-layer 2D views.
    [[nodiscard("creating a view and dropping it is always a bug")]]
    vk::raii::ImageView createImageView(const VmaImage& image,
                                        vk::Format format,
                                        vk::ImageAspectFlags aspectFlags,
                                        uint32_t mipLevels = 1) const;

    // Upload-path copy (staging buffer → TransferDst-optimized image).
    // Copies one tightly packed region into the base mip of every layer.
    void copyBufferToImage(vk::raii::CommandBuffer& cmd,
                           const VmaBuffer& buffer,
                           const VmaImage& image,
                           uint32_t width,
                           uint32_t height,
                           uint32_t baseArrayLayer = 0,
                           uint32_t layerCount = 1) const;

    // Single sync2 image-barrier implementation used by command recording.
    void imageBarrier(vk::raii::CommandBuffer& cmd,
                      vk::Image image,
                      vk::ImageLayout oldLayout,
                      vk::ImageLayout newLayout,
                      vk::AccessFlags2 srcAccess,
                      vk::AccessFlags2 dstAccess,
                      vk::PipelineStageFlags2 srcStage,
                      vk::PipelineStageFlags2 dstStage,
                      vk::ImageAspectFlags aspect,
                      uint32_t layerCount = 1,
                      uint32_t baseMip = 0, uint32_t mipCount = 1) const;

    void bufferBarrier(vk::raii::CommandBuffer& cmd,
                       vk::Buffer buffer,
                       vk::AccessFlags2 srcAccess,
                       vk::AccessFlags2 dstAccess,
                       vk::PipelineStageFlags2 srcStage,
                       vk::PipelineStageFlags2 dstStage) const;

    // sync1 barrier path for one-shot uploads (Undefined→TransferDst,
    // TransferDst→ShaderReadOnly).
    void transitionImageLayout(vk::raii::CommandBuffer& cmd,
                               const VmaImage& image,
                               vk::ImageLayout oldLayout,
                               vk::ImageLayout newLayout,
                               uint32_t mipLevels,
                               uint32_t layerCount = 1) const;

    [[nodiscard]] vk::Format findSupportedFormat(
        std::span<const vk::Format> candidates,
        vk::ImageTiling tiling,
        vk::FormatFeatureFlags features) const;

    [[nodiscard]] vk::FormatProperties formatProperties(vk::Format format) const {
        return physicalDevice_->getFormatProperties(format);
    }

private:
    // Non-owning; the composition root keeps device/physicalDevice alive.
    vk::raii::PhysicalDevice* physicalDevice_ = nullptr;
    vk::raii::Device*         device_         = nullptr;
};

}  // namespace rhi