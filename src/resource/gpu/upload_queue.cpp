#include "resource/gpu/upload_queue.hpp"

#include "rhi/device/rhi_factory.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace resource {

rhi::VmaBuffer UploadQueue::uploadBuffer(const void* data,
                                    vk::DeviceSize size, vk::BufferUsageFlags usage) {
    // --- Host-visible staging buffer ---
    vk::BufferCreateInfo stagingInfo{};
    stagingInfo.setSize(size).setUsage(vk::BufferUsageFlagBits::eTransferSrc);
    VmaAllocationCreateInfo stagingCI{};
    stagingCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    stagingCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    rhi::VmaBuffer stagingBuffer(allocator_, static_cast<const VkBufferCreateInfo&>(stagingInfo), stagingCI);

    void* dataStaging = stagingBuffer.map();
    std::memcpy(dataStaging, data, size);
    stagingBuffer.unmap();

    // --- Device-local destination buffer ---
    vk::BufferCreateInfo bufferInfo{};
    bufferInfo.setSize(size).setUsage(usage).setSharingMode(vk::SharingMode::eExclusive);
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO;
    rhi::VmaBuffer deviceBuffer(allocator_, static_cast<const VkBufferCreateInfo&>(bufferInfo), allocCI);

    vk::raii::CommandBuffer commandBuffer = pool_.beginSingleTimeCommands();
    commandBuffer.copyBuffer(stagingBuffer.getHandle(), deviceBuffer.getHandle(),
                             vk::BufferCopy(0, 0, size));
    pool_.endSingleTimeCommands(std::move(commandBuffer));
    return deviceBuffer;
}

void UploadQueue::uploadImage(const TextureUpload& upload, const TextureDesc& desc,
                              rhi::VmaImage& image) {
    if (upload.data.empty()) {
        throw std::invalid_argument("UploadQueue: texture upload has no data");
    }
    if (upload.regions.empty()) {
        throw std::invalid_argument("UploadQueue: texture upload has no regions");
    }

    const vk::DeviceSize size = static_cast<vk::DeviceSize>(upload.data.size());

    // --- Host-visible staging buffer ---
    vk::BufferCreateInfo stagingInfo{};
    stagingInfo.setSize(size).setUsage(vk::BufferUsageFlagBits::eTransferSrc);
    VmaAllocationCreateInfo stagingCI{};
    stagingCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    stagingCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    rhi::VmaBuffer stagingBuffer(allocator_, static_cast<const VkBufferCreateInfo&>(stagingInfo), stagingCI);

    void* dataStaging = stagingBuffer.map();
    std::memcpy(dataStaging, upload.data.data(), upload.data.size());
    stagingBuffer.unmap();

    // --- Undefined → TransferDst for every mip and layer, then copy all
    //     caller-described regions from the single staging buffer ---
    vk::raii::CommandBuffer commandBuffer = pool_.beginSingleTimeCommands();
    factory_.transitionImageLayout(commandBuffer, image,
                                  vk::ImageLayout::eUndefined,
                                  vk::ImageLayout::eTransferDstOptimal, desc.mipLevels,
                                  desc.arrayLayers);
    for (const TextureUploadRegion& region : upload.regions) {
        vk::BufferImageCopy copy{};
        copy.setBufferOffset(region.bufferOffset)
            .setBufferRowLength(region.bufferRowLength)
            .setBufferImageHeight(region.bufferImageHeight)
            .setImageSubresource({vk::ImageAspectFlagBits::eColor, region.mipLevel,
                                  region.baseArrayLayer, region.layerCount})
            .setImageOffset({0, 0, 0})
            .setImageExtent(region.extent);
        commandBuffer.copyBufferToImage(stagingBuffer.getHandle(), image.getHandle(),
                                        vk::ImageLayout::eTransferDstOptimal, copy);
    }
    pool_.endSingleTimeCommands(std::move(commandBuffer));

    // --- Mip chain (transitions to ShaderReadOnly along the way), or a plain
    //     TransferDst → ShaderReadOnly transition for non-generated chains ---
    if (desc.generateMips && desc.mipLevels > 1) {
        generateMipmaps(image, desc, false);
    } else {
        vk::raii::CommandBuffer finalTransition = pool_.beginSingleTimeCommands();
        factory_.transitionImageLayout(finalTransition, image,
                                      vk::ImageLayout::eTransferDstOptimal,
                                      vk::ImageLayout::eShaderReadOnlyOptimal, desc.mipLevels,
                                      desc.arrayLayers);
        pool_.endSingleTimeCommands(std::move(finalTransition));
    }
}

void UploadQueue::finishComputedImage(const rhi::VmaImage& image, const TextureDesc& desc) {
    generateMipmaps(image, desc, true);
}

void UploadQueue::generateMipmaps(const rhi::VmaImage& image, const TextureDesc& desc,
                                  bool computedBase) {
    using Layout = vk::ImageLayout;
    using Access = vk::AccessFlagBits2;
    using Stage = vk::PipelineStageFlagBits2;
    constexpr auto readers = Stage::eFragmentShader | Stage::eComputeShader;
    constexpr auto color = vk::ImageAspectFlagBits::eColor;
    if (desc.mipLevels > 1) {
        constexpr auto required = vk::FormatFeatureFlagBits::eBlitSrc |
                                  vk::FormatFeatureFlagBits::eBlitDst |
                                  vk::FormatFeatureFlagBits::eSampledImageFilterLinear;
        if ((factory_.formatProperties(desc.format).optimalTilingFeatures & required) != required) {
            throw std::runtime_error("Texture format does not support linear blitting");
        }
    }

    auto cmd = pool_.beginSingleTimeCommands();
    if (computedBase && desc.mipLevels > 1) {
        factory_.imageBarrier(cmd, image.getHandle(), Layout::eUndefined, Layout::eTransferDstOptimal,
                              {}, Access::eTransferWrite, {}, Stage::eTransfer,
                              color, desc.arrayLayers, 1, desc.mipLevels - 1);
    }
    auto layout = computedBase ? Layout::eGeneral : Layout::eTransferDstOptimal;
    auto stage = computedBase ? Stage::eComputeShader : Stage::eTransfer;
    auto access = computedBase ? Access::eShaderStorageWrite : Access::eTransferWrite;
    vk::Offset3D size(desc.extent.width, desc.extent.height, 1);
    for (uint32_t mip = 1; mip < desc.mipLevels; ++mip) {
        factory_.imageBarrier(cmd, image.getHandle(), layout, Layout::eTransferSrcOptimal,
                              access, Access::eTransferRead, stage, Stage::eTransfer,
                              color, desc.arrayLayers, mip - 1);
        const vk::Offset3D next(std::max(1, size.x / 2), std::max(1, size.y / 2), 1);
        vk::ImageBlit blit{};
        blit.setSrcSubresource({color, mip - 1, 0, desc.arrayLayers})
            .setDstSubresource({color, mip, 0, desc.arrayLayers});
        blit.srcOffsets[1] = size;
        blit.dstOffsets[1] = next;
        cmd.blitImage(image.getHandle(), Layout::eTransferSrcOptimal,
                      image.getHandle(), Layout::eTransferDstOptimal, blit, desc.filter);
        factory_.imageBarrier(cmd, image.getHandle(), Layout::eTransferSrcOptimal,
                              Layout::eShaderReadOnlyOptimal, Access::eTransferRead,
                              Access::eShaderSampledRead, Stage::eTransfer, readers,
                              color, desc.arrayLayers, mip - 1);
        size = next;
        layout = Layout::eTransferDstOptimal;
        stage = Stage::eTransfer;
        access = Access::eTransferWrite;
    }
    factory_.imageBarrier(cmd, image.getHandle(), layout, Layout::eShaderReadOnlyOptimal,
                          access, Access::eShaderSampledRead, stage, readers,
                          color, desc.arrayLayers, desc.mipLevels - 1);
    pool_.endSingleTimeCommands(std::move(cmd));
}

}  // namespace resource
