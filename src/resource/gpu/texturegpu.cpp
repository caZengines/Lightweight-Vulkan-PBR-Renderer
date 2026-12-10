#include "resource/gpu/texturegpu.hpp"

#include "resource/gpu/upload_queue.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace resource {
namespace {

uint32_t calculateMipLevels(const TextureDesc& desc, uint32_t width, uint32_t height) {
    if (!desc.generateMips || width == 0 || height == 0) {
        return 1;
    }
    return static_cast<uint32_t>(std::floor(std::log2(std::max(width, height)))) + 1;
}

void validateTextureDesc(const TextureDesc& desc, const TextureUpload& upload,
                         uint32_t mipLevels) {
    if (upload.width == 0 || upload.height == 0) {
        throw std::invalid_argument("TextureGPU: texture dimensions must be non-zero");
    }
    if (upload.pixels.empty()) {
        throw std::invalid_argument("TextureGPU: texture upload has no pixels");
    }
    if (desc.format == vk::Format::eUndefined) {
        throw std::invalid_argument("TextureGPU: texture format is undefined");
    }
    if (!(desc.usages & vk::ImageUsageFlagBits::eTransferDst) ||
        !(desc.usages & vk::ImageUsageFlagBits::eSampled)) {
        throw std::invalid_argument(
            "TextureGPU: usages must include transfer-dst and sampled");
    }
    if (mipLevels > 1 && !(desc.usages & vk::ImageUsageFlagBits::eTransferSrc)) {
        throw std::invalid_argument(
            "TextureGPU: mip generation requires transfer-src usage");
    }
    if (desc.kind == TextureKind::eCube && upload.width != upload.height) {
        throw std::invalid_argument("TextureGPU: cube textures must be square");
    }
}

} // namespace

TextureGPU::TextureGPU(VmaAllocator allocator, UploadQueue& uploadQueue,
                       const rhi::RhiFactory& rhiFactory, const TextureDesc& desc,
                       const TextureUpload& upload)
    : desc_(desc),
      width_(upload.width),
      height_(upload.height),
      mipLevels_(calculateMipLevels(desc, upload.width, upload.height)) {
    validateTextureDesc(desc_, upload, mipLevels_);

    vk::ImageCreateFlags imageFlags{};
    if (desc_.kind == TextureKind::eCube) {
        imageFlags |= vk::ImageCreateFlagBits::eCubeCompatible;
    }

    vk::ImageCreateInfo imageCI{};
    imageCI.setExtent({width_, height_, 1})
           .setFormat(desc_.format)
           .setMipLevels(mipLevels_)
           .setSamples(vk::SampleCountFlagBits::e1)
           .setTiling(vk::ImageTiling::eOptimal)
           .setUsage(desc_.usages)
           .setArrayLayers(desc_.layerCount())
           .setImageType(vk::ImageType::e2D)
           .setFlags(imageFlags);

    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    vmaImage_ = rhi::VmaImage(allocator,
                              static_cast<const VkImageCreateInfo&>(imageCI),
                              allocCI);

    uploadQueue.uploadImage(upload.pixels.data(),
                            static_cast<vk::DeviceSize>(upload.pixels.size()),
                            vmaImage_, width_, height_, mipLevels_, desc_.format,
                            desc_.filter, desc_.layerCount());

    rhi::ImageViewDesc viewDesc{};
    viewDesc.format         = desc_.format;
    viewDesc.viewType       = desc_.viewType();
    viewDesc.aspect         = vk::ImageAspectFlagBits::eColor;
    viewDesc.mipLevels      = mipLevels_;
    viewDesc.layerCount     = desc_.layerCount();
    textureImageView_ = rhiFactory.createImageView(vmaImage_, viewDesc);
}

} // namespace resource
