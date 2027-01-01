#pragma once
#include "resource/gpu/texturegpu.hpp"
#include "rhi/command/command_pool.hpp"
#include "rhi/memory/vma_allocator.hpp"

#include <cstdint>


#include <vulkan/vulkan_raii.hpp>

namespace rhi {
class RhiFactory;
}  // namespace rhi

namespace resource {

// One-shot GPU uploads through the transient command pool (Layer 2).
// Owns the staging-buffer + single-submit logic, so MeshGPU/TextureGPU (and
// Buffer<T>) never create or upload buffers themselves.  View creation and
// layout transitions come from the injected rhi::RhiFactory.
class UploadQueue {
    public:
        explicit UploadQueue(rhi::CommandPool& transientPool, const rhi::RhiFactory& factory,
                             VmaAllocator allocator)
            : pool_(transientPool), factory_(factory), allocator_(allocator) {}

        UploadQueue(const UploadQueue&) = delete;
        UploadQueue& operator=(const UploadQueue&) = delete;

        // Create a device-local buffer of `size` bytes with `usage` and upload
        // `data` through a host-visible staging buffer (one single-time submit).
        rhi::VmaBuffer uploadBuffer(const void* data, vk::DeviceSize size,
                                    vk::BufferUsageFlags usage);

        // Upload the caller-described regions into an existing image (created
        // with eTransferDst|eSampled): Undefined → TransferDst → copy regions →
        // (mipmap generation when generateMips and mipLevels > 1) →
        // ShaderReadOnly. One single-time submit per stage.
        void uploadImage(const TextureUpload& upload, const TextureDesc& desc, rhi::VmaImage& image);

        // Mip 0 was written by compute in General. All other levels are undefined.
        void finishComputedImage(const rhi::VmaImage& image, const TextureDesc& desc);

        [[nodiscard]] VmaAllocator allocator() const noexcept { return allocator_; }

        rhi::CommandPool& pool() { return pool_; }

    private:
        rhi::CommandPool& pool_;
        const rhi::RhiFactory& factory_;
        VmaAllocator allocator_;

        // Blit-based mip chain generation covering every array layer.
        void generateMipmaps(const rhi::VmaImage& image, const TextureDesc& desc,
                             bool computedBase);
};

}  // namespace resource
