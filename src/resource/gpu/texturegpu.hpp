#pragma once

#include "rhi/memory/vma_allocator.hpp"

#include <cstdint>
#include <span>

#include <vulkan/vulkan_raii.hpp>

namespace rhi {
class RhiFactory;
}

namespace resource {

class UploadQueue;

enum class TextureKind : uint8_t {
    e2D,
    eCube
};

// Storage and sampling policy for a TextureGPU. Dimensions are taken from the
// uploaded pixels; kind determines the image's array-layer count and view type.
struct TextureDesc {
    vk::Format          format = vk::Format::eUndefined;
    vk::Filter          filter = vk::Filter::eLinear;
    vk::ImageUsageFlags usages = vk::ImageUsageFlagBits::eTransferSrc |
                                 vk::ImageUsageFlagBits::eTransferDst |
                                 vk::ImageUsageFlagBits::eSampled;
    TextureKind         kind = TextureKind::e2D;
    bool                generateMips = true;

    [[nodiscard]] constexpr uint32_t layerCount() const noexcept {
        return kind == TextureKind::eCube ? 6u : 1u;
    }

    [[nodiscard]] constexpr vk::ImageViewType viewType() const noexcept {
        return kind == TextureKind::eCube ? vk::ImageViewType::eCube
                                          : vk::ImageViewType::e2D;
    }
};

// Tightly packed base-level pixels for every layer. Cube faces use Vulkan's
// +X, -X, +Y, -Y, +Z, -Z order and must be square.
struct TextureUpload {
    std::span<const uint8_t> pixels;
    uint32_t                 width = 0;
    uint32_t                 height = 0;
};

// ---------------------------------------------------------------------------
// TextureGPU — owns a sampled image and the view covering all its layers/mips.
// ResourceRegistry is the intended creator/owner. Construction synchronously
// uploads the base level and optionally generates the mip chain.
// ---------------------------------------------------------------------------
class TextureGPU {
    public:
        TextureGPU(const TextureGPU&) = delete;
        TextureGPU& operator=(const TextureGPU&) = delete;

        TextureGPU(VmaAllocator allocator, UploadQueue& uploadQueue,
                   const rhi::RhiFactory& rhiFactory, const TextureDesc& desc,
                   const TextureUpload& upload);

        [[nodiscard]] vk::ImageView view() const noexcept { return *textureImageView_; }
        [[nodiscard]] vk::Format format() const noexcept { return desc_.format; }
        [[nodiscard]] uint32_t mipLevels() const noexcept { return mipLevels_; }
        [[nodiscard]] uint32_t width() const noexcept { return width_; }
        [[nodiscard]] uint32_t height() const noexcept { return height_; }
        [[nodiscard]] TextureKind kind() const noexcept { return desc_.kind; }
        [[nodiscard]] vk::ImageViewType viewType() const noexcept { return desc_.viewType(); }
        [[nodiscard]] uint32_t layerCount() const noexcept { return desc_.layerCount(); }

    private:
        TextureDesc          desc_;
        uint32_t             width_     = 0;
        uint32_t             height_    = 0;
        uint32_t             mipLevels_ = 1;

        rhi::VmaImage        vmaImage_;
        vk::raii::ImageView  textureImageView_ = nullptr;
};

} // namespace resource
