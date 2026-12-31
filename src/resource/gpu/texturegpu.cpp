#include "resource/gpu/texturegpu.hpp"

#include "resource/gpu/upload_queue.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace resource {
namespace {

uint32_t maxMipLevels(const TextureDesc& desc) {
    if (desc.extent.width == 0 || desc.extent.height == 0) {
        return 1;
    }
    return static_cast<uint32_t>(
               std::floor(std::log2(std::max(desc.extent.width, desc.extent.height)))) +
           1;
}

uint32_t resolveMipLevels(const TextureDesc& desc) {
    if (desc.mipLevels != 0) {
        return desc.mipLevels;
    }
    return desc.generateMips ? maxMipLevels(desc) : 1;
}

void validateTextureDesc(const TextureDesc& desc,
                         uint32_t mipLevels) {
    if (desc.imageType != vk::ImageType::e2D) {
        throw std::invalid_argument("TextureGPU: only 2D images are supported");
    }
    if (desc.extent.width == 0 || desc.extent.height == 0 || desc.extent.depth != 1) {
        throw std::invalid_argument(
            "TextureGPU: 2D extent must have non-zero width/height and depth 1");
    }
    if (desc.arrayLayers == 0) {
        throw std::invalid_argument("TextureGPU: array layer count must be non-zero");
    }
    if (desc.samples != vk::SampleCountFlagBits::e1) {
        throw std::invalid_argument("TextureGPU: sampled textures must be single-sample");
    }
    if (desc.format == vk::Format::eUndefined) {
        throw std::invalid_argument("TextureGPU: texture format is undefined");
    }
    if (!(desc.usages & vk::ImageUsageFlagBits::eSampled)) {
        throw std::invalid_argument("TextureGPU: sampled usage required");
    }
    if (mipLevels > maxMipLevels(desc)) {
        throw std::invalid_argument("TextureGPU: mip level count exceeds the image size");
    }
    if (desc.generateMips && mipLevels > 1 &&
        !(desc.usages & vk::ImageUsageFlagBits::eTransferSrc)) {
        throw std::invalid_argument(
            "TextureGPU: mip generation requires transfer-src usage");
    }

    const bool cubeCompatible =
        !!(desc.flags & vk::ImageCreateFlagBits::eCubeCompatible);
    if (cubeCompatible) {
        if (desc.arrayLayers != 6) {
            throw std::invalid_argument(
                "TextureGPU: cube-compatible images require exactly six layers");
        }
        if (desc.extent.width != desc.extent.height) {
            throw std::invalid_argument("TextureGPU: cube textures must be square");
        }
    }
}

void validateUpload(const TextureDesc& desc, const TextureUpload& upload) {
    if (!(desc.usages & vk::ImageUsageFlagBits::eTransferDst)) {
        throw std::invalid_argument("TextureGPU: transfer-dst usage required for upload");
    }
    if (upload.data.empty()) {
        throw std::invalid_argument("TextureGPU: texture upload has no data");
    }
    if (upload.regions.empty()) {
        throw std::invalid_argument("TextureGPU: texture upload has no regions");
    }
    for (const TextureUploadRegion& region : upload.regions) {
        if (region.layerCount == 0) {
            throw std::invalid_argument(
                "TextureGPU: upload region layer count must be non-zero");
        }
        if (region.mipLevel >= desc.mipLevels) {
            throw std::invalid_argument("TextureGPU: upload region mip is out of range");
        }
        if (region.baseArrayLayer > desc.arrayLayers ||
            region.layerCount > desc.arrayLayers - region.baseArrayLayer) {
            throw std::invalid_argument(
                "TextureGPU: upload region layers are out of range");
        }
        if (region.extent.width == 0 || region.extent.height == 0 ||
            region.extent.depth != 1) {
            throw std::invalid_argument(
                "TextureGPU: upload region extent must be non-zero 2D");
        }

        const uint32_t mipWidth =
            std::max(1u, desc.extent.width >> region.mipLevel);
        const uint32_t mipHeight =
            std::max(1u, desc.extent.height >> region.mipLevel);
        if (region.extent.width > mipWidth || region.extent.height > mipHeight) {
            throw std::invalid_argument(
                "TextureGPU: upload region extent exceeds the mip dimensions");
        }
    }
}

} // namespace

TextureGPU::TextureGPU(VmaAllocator allocator, UploadQueue& uploadQueue,
                       const rhi::RhiFactory& rhiFactory, const TextureDesc& desc,
                       const TextureUpload& upload)
    : TextureGPU(allocator, rhiFactory, desc) {
    validateUpload(desc_, upload);
    uploadQueue.uploadImage(upload, desc_, vmaImage_);
}

TextureGPU::TextureGPU(VmaAllocator allocator, const rhi::RhiFactory& rhiFactory,
                       const TextureDesc& desc)
    : desc_(desc) {
    desc_.mipLevels = resolveMipLevels(desc_);
    validateTextureDesc(desc_, desc_.mipLevels);

    vk::ImageCreateInfo imageCI{};
    imageCI.setExtent(desc_.extent)
           .setFormat(desc_.format)
           .setMipLevels(desc_.mipLevels)
           .setSamples(desc_.samples)
           .setTiling(vk::ImageTiling::eOptimal)
           .setUsage(desc_.usages)
           .setArrayLayers(desc_.arrayLayers)
           .setImageType(desc_.imageType)
           .setFlags(desc_.flags);

    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    vmaImage_ = rhi::VmaImage(allocator,
                              static_cast<const VkImageCreateInfo&>(imageCI),
                              allocCI);

    const bool cubeCompatible =
        !!(desc_.flags & vk::ImageCreateFlagBits::eCubeCompatible);
    TextureViewDesc viewDesc{};
    viewDesc.type = cubeCompatible
                        ? vk::ImageViewType::eCube
                        : (desc_.arrayLayers > 1 ? vk::ImageViewType::e2DArray
                                                 : vk::ImageViewType::e2D);
    viewDesc.aspect         = vk::ImageAspectFlagBits::eColor;
    viewDesc.baseMipLevel   = 0;
    viewDesc.levelCount     = desc_.mipLevels;
    viewDesc.baseArrayLayer = 0;
    viewDesc.layerCount     = desc_.arrayLayers;

    rhi::ImageViewDesc rhiViewDesc{};
    rhiViewDesc.format         = desc_.format;
    rhiViewDesc.viewType       = viewDesc.type;
    rhiViewDesc.aspect         = viewDesc.aspect;
    rhiViewDesc.baseMipLevel   = viewDesc.baseMipLevel;
    rhiViewDesc.mipLevels      = viewDesc.levelCount;
    rhiViewDesc.baseArrayLayer = viewDesc.baseArrayLayer;
    rhiViewDesc.layerCount     = viewDesc.layerCount;
    textureImageView_ = rhiFactory.createImageView(vmaImage_, rhiViewDesc);
}

} // namespace resource
