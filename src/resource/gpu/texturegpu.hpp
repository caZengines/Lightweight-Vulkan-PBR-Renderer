#pragma once

#include "rhi/memory/vma_allocator.hpp"
#include "vulkan/vulkan.hpp"

#include <cstdint>
#include <span>

#include <vulkan/vulkan_raii.hpp>

namespace rhi {
class RhiFactory;
}

namespace resource {

class UploadQueue;

// Storage and sampling policy for a TextureGPU. extent and arrayLayers
// describe the image; upload regions select the pixels copied into it.
struct TextureDesc {
    vk::ImageType       imageType = vk::ImageType::e2D;
    vk::Extent3D        extent{1, 1, 1};

    uint32_t            arrayLayers = 1;
    uint32_t            mipLevels   = 0; // 0 means auto compute max miplevels

    vk::Format              format = vk::Format::eUndefined;
    vk::Filter              filter = vk::Filter::eLinear;
    vk::ImageUsageFlags     usages = vk::ImageUsageFlagBits::eTransferSrc |
                                 vk::ImageUsageFlagBits::eTransferDst |
                                 vk::ImageUsageFlagBits::eSampled;

    vk::ImageCreateFlags    flags{};
    vk::SampleCountFlagBits samples = vk::SampleCountFlagBits::e1;
    bool                    generateMips = true;

};

struct TextureViewDesc {
    vk::ImageViewType    type = vk::ImageViewType::e2D;

    vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;

    uint32_t baseMipLevel  = 0;
    uint32_t levelCount    = 1;

    uint32_t baseArrayLayer = 0;
    uint32_t layerCount     = 1;
};

// =================== -Upload Setting- ===================

struct TextureUploadRegion {
    vk::DeviceSize bufferOffset = 0;

    uint32_t mipLevel = 0;

    uint32_t baseArrayLayer = 0;
    uint32_t layerCount = 1;

    vk::Extent3D extent{};

    uint32_t bufferRowLength = 0;
    uint32_t bufferImageHeight = 0;
};

// Pixel bytes plus the image regions they populate. Region offsets refer to
// data; cube faces use Vulkan's +X, -X, +Y, -Y, +Z, -Z order and must be
// square. The spans only need to live for the TextureGPU construction call.
struct TextureUpload {
    std::span<const std::byte> data;
    std::span<const TextureUploadRegion> regions;
};
// =========================================================

// ---------------------------------------------------------------------------
// TextureGPU — owns a sampled image and the view covering all its layers/mips.
// ResourceRegistry is the intended creator/owner. Storage targets are filled by
// a synchronous producer before the registry publishes them.
// ---------------------------------------------------------------------------
class TextureGPU {
    public:
        TextureGPU(const TextureGPU&) = delete;
        TextureGPU& operator=(const TextureGPU&) = delete;

        [[nodiscard]] const rhi::VmaImage& image() const noexcept { return vmaImage_; }
        [[nodiscard]] const TextureDesc& desc() const noexcept { return desc_; }
        [[nodiscard]] vk::ImageView view() const noexcept { return *textureImageView_; }
        [[nodiscard]] vk::Format format() const noexcept { return desc_.format; }
        [[nodiscard]] uint32_t mipLevels() const noexcept { return desc_.mipLevels; }

    private:
        friend class ResourceRegistry;
        TextureGPU(VmaAllocator allocator, const rhi::RhiFactory& factory,
                   const TextureDesc& desc);
        TextureGPU(VmaAllocator allocator, UploadQueue& uploadQueue,
           const rhi::RhiFactory& rhiFactory, const TextureDesc& desc,
           const TextureUpload& upload);

        
        TextureDesc          desc_{};
        rhi::VmaImage        vmaImage_;
        vk::raii::ImageView  textureImageView_ = nullptr;
};

} // namespace resource
