#pragma once
#include "resource/asset/asset_handle.hpp"
#include "resource/gpu/texturegpu.hpp"
#include "resource/data/image_data.hpp"
#include "resource/data/mesh_data.hpp"
#include "resource/gpu/upload_queue.hpp"
#include "rhi/memory/vma_allocator.hpp"

#include <cstdint>
#include <memory>
#include <functional>
#include <unordered_map>


#include <vulkan/vulkan_raii.hpp>

namespace rhi {
class RhiFactory;
}  // namespace rhi

namespace resource {

class AssetRegistry;
class ResourceRegistry;

// Both images are borrowed. Leave the six base faces in General after
// compute writes. The registry builds the remaining mips before publication.
using PanoramaConverter = std::function<void(const TextureGPU& panorama,
                                             const rhi::VmaImage& cube, uint32_t faceSize)>;

// ---------------------------------------------------------------------------
// MeshGPU — GPU half of a mesh: vertex + index buffers only
// Created and owned by ResourceRegistry.
// ---------------------------------------------------------------------------
class MeshGPU {
    public:
        MeshGPU(const MeshGPU&) = delete;
        MeshGPU& operator=(const MeshGPU&) = delete;

        VkBuffer vertexBuffer() const { return vertexBuffer_.getHandle(); }
        VkBuffer indexBuffer()  const { return indexBuffer_.getHandle(); }
        uint32_t vertexCount()  const { return vertexCount_; }
        uint32_t indexCount()   const { return indexCount_; }

    private:
        friend class ResourceRegistry;
        MeshGPU() = default;

        rhi::VmaBuffer vertexBuffer_;
        rhi::VmaBuffer indexBuffer_;
        uint32_t       vertexCount_ = 0;
        uint32_t       indexCount_  = 0;
};

// ---------------------------------------------------------------------------
// ResourceRegistry — owns the GPU assets (id → MeshGPU/TextureGPU) and the
// built-in 1×1 fallback textures (Null Object defaults). Creation (GPU upload)
// goes through UploadQueue; path caching/refcounting lives in AssetRegistry.
// ---------------------------------------------------------------------------
class ResourceRegistry {
    public:
        ResourceRegistry(VmaAllocator allocator, UploadQueue& uploadQueue,
                         const rhi::RhiFactory& rhiFactory);
        ResourceRegistry(const ResourceRegistry&) = delete;
        ResourceRegistry& operator=(const ResourceRegistry&) = delete;

        // --- GPU resource factories (upload through UploadQueue) ---
        // Returns the registry id; wrap into an AssetHandle via AssetRegistry.
        uint32_t createMeshGPU(const MeshData& data);
        // Generic path: upload supplies tightly packed pixels for every layer.
        uint32_t createTextureGPU(const TextureUpload& upload, const TextureDesc& desc);
        // Convenience path for a single-layer ImageData upload.
        uint32_t createTextureGPU(const ImageData& image, const TextureDesc& desc);

        uint32_t createEnvironment(const ImageData& panorama, const PanoramaConverter& convert);

        // Caller owns the target and must initialize its contents and layout.
        [[nodiscard]] std::unique_ptr<TextureGPU> createStorageTexture(const TextureDesc& desc) const;

        // --- Lookups (handle must be valid) ---
        const MeshGPU&    mesh(const AssetHandle& handle) const;
        const TextureGPU& texture(const AssetHandle& handle) const;

        // --- Built-in 1×1 fallback textures (Null Object defaults) ---
        // Lazily created on first use; registry-owned, never unloaded.
        const TextureGPU& defaultAlbedo() const;
        const TextureGPU& defaultNormal() const;

        // --- default environment (Null Object defaults)---
        const TextureGPU& defaultEnvironment() const;

        // Remove the GPU asset for `id` (called by AssetRegistry on last release).
        void unregister(uint32_t id);

        VmaAllocator allocator() const { return allocator_; }
        UploadQueue& uploadQueue() { return uploadQueue_; }

    private:
        std::unique_ptr<TextureGPU> buildTextureGPU(const ImageData& image,
                                                    const TextureDesc& desc) const;
        std::unique_ptr<TextureGPU> buildTextureGPU(const TextureUpload& upload,
                                                    const TextureDesc& desc) const;

        VmaAllocator allocator_;
        UploadQueue& uploadQueue_;
        const rhi::RhiFactory& rhiFactory_;

        std::unordered_map<uint32_t, std::unique_ptr<MeshGPU>>    meshes_;
        std::unordered_map<uint32_t, std::unique_ptr<TextureGPU>> textures_;
        uint32_t nextId_ = 1;  // 0 is reserved for the null handle

        mutable std::unique_ptr<TextureGPU> defaultAlbedo_;
        mutable std::unique_ptr<TextureGPU> defaultNormal_;
        mutable std::unique_ptr<TextureGPU> defaultEnvironment_;
};

}  // namespace resource
