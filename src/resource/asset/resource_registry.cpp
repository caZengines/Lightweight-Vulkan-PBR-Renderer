#include "resource/asset/resource_registry.hpp"

#include "resource/asset/asset_registry.hpp"
#include "resource/gpu/texturegpu.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <array>
#include <span>
#include <stdexcept>
#include <utility>

namespace resource {

// ===========================================================================
// AssetHandle — refcounting is delegated to the AssetRegistry that minted it.
// ===========================================================================

AssetHandle::AssetHandle(AssetRegistry* registry, uint32_t id) noexcept
    : registry_(registry), id_(id) {}

AssetHandle::AssetHandle(const AssetHandle& other)
    : registry_(other.registry_), id_(other.id_) {
    if (registry_ && id_) {
        registry_->retain(id_);
    }
}

AssetHandle& AssetHandle::operator=(const AssetHandle& other) {
    AssetHandle temp(other);
    this->swap(temp);
    return *this;
}

AssetHandle::AssetHandle(AssetHandle&& other) noexcept
    : registry_(std::exchange(other.registry_, nullptr)),
      id_(std::exchange(other.id_, 0)) {}

AssetHandle& AssetHandle::operator=(AssetHandle&& other) noexcept {
    if(*this != other) {
        if(registry_ && id_) {
            registry_->release(id_);
        }
        registry_ = std::exchange(other.registry_, nullptr);
        id_       = std::exchange(other.id_, 0);
    }
    return *this;
}

AssetHandle::~AssetHandle() {
    if (registry_ && id_) {
        registry_->release(id_);
    }
}

// ===========================================================================
// ResourceRegistry
// ===========================================================================

ResourceRegistry::ResourceRegistry(VmaAllocator allocator, UploadQueue& uploadQueue,
                                   const rhi::RhiFactory& rhiFactory)
    : allocator_(allocator), uploadQueue_(uploadQueue), rhiFactory_(rhiFactory) {}

uint32_t ResourceRegistry::createMeshGPU(const MeshData& data) {
    if (data.empty()) {
        throw std::runtime_error("ResourceRegistry: cannot create MeshGPU from empty MeshData");
    }

    std::unique_ptr<MeshGPU> gpu(new MeshGPU());
    gpu->vertexCount_ = static_cast<uint32_t>(data.vertices().size());
    gpu->indexCount_  = static_cast<uint32_t>(data.indices().size());

    gpu->vertexBuffer_ = uploadQueue_.uploadBuffer(
        data.vertices().data(),
        sizeof(resource::Vertex) * data.vertices().size(),
        vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst);
    gpu->indexBuffer_ = uploadQueue_.uploadBuffer(
        data.indices().data(),
        sizeof(uint32_t) * data.indices().size(),
        vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst);

    const uint32_t id = nextId_++;
    meshes_[id] = std::move(gpu);
    return id;
}

uint32_t ResourceRegistry::createTextureGPU(const TextureUpload& upload,
                                            const TextureDesc& desc) {
    auto gpu = buildTextureGPU(upload, desc);
    const uint32_t id = nextId_++;
    textures_[id] = std::move(gpu);
    return id;
}

uint32_t ResourceRegistry::createTextureGPU(const ImageData& image,
                                            const TextureDesc& desc) {
    TextureDesc imageDesc = desc;
    imageDesc.imageType   = vk::ImageType::e2D;
    imageDesc.extent      = vk::Extent3D(image.width(), image.height(), 1);
    imageDesc.arrayLayers = 1;

    const TextureUploadRegion region{
        0, 0, 0, 1, vk::Extent3D(image.width(), image.height(), 1), 0, 0};
    const TextureUpload upload{
        std::as_bytes(std::span<const uint8_t>(image.pixels())),
        std::span<const TextureUploadRegion>(&region, 1)};
    return createTextureGPU(upload, imageDesc);
}

std::unique_ptr<TextureGPU> ResourceRegistry::buildTextureGPU(const TextureUpload& upload,
                                                              const TextureDesc& desc) const {
    return std::unique_ptr<TextureGPU>(new TextureGPU{allocator_, uploadQueue_, rhiFactory_, desc, upload});
}

const MeshGPU& ResourceRegistry::mesh(const AssetHandle& handle) const {
    auto it = meshes_.find(handle.id());
    if (it == meshes_.end()) {
        throw std::runtime_error("ResourceRegistry: invalid mesh handle (id=" +
                                 std::to_string(handle.id()) + ")");
    }
    return *it->second;
}

const TextureGPU& ResourceRegistry::texture(const AssetHandle& handle) const {
    auto it = textures_.find(handle.id());
    if (it == textures_.end()) {
        throw std::runtime_error("ResourceRegistry: invalid texture handle (id=" +
                                 std::to_string(handle.id()) + ")");
    }
    return *it->second;
}

const TextureGPU& ResourceRegistry::defaultAlbedo() const {
    if (!defaultAlbedo_) {
        // 1×1 opaque white.
        constexpr uint8_t kWhite[4] = {255, 255, 255, 255};
        const TextureUploadRegion region{0, 0, 0, 1, vk::Extent3D(1, 1, 1), 0, 0};
        const TextureUpload upload{
            std::as_bytes(std::span<const uint8_t>(kWhite)),
            std::span<const TextureUploadRegion>(&region, 1)};
        TextureDesc desc{};
        desc.extent      = vk::Extent3D(1, 1, 1);
        desc.arrayLayers = 1;
        desc.format      = vk::Format::eR8G8B8A8Srgb;
        defaultAlbedo_   = buildTextureGPU(upload, desc);
    }
    return *defaultAlbedo_;
}

const TextureGPU& ResourceRegistry::defaultNormal() const {
    if (!defaultNormal_) {
        // 1×1 flat tangent-space normal (0,0,1): (R=128, G=128, B=255, A=255)
        constexpr uint8_t kFlatNormal[4] = {128, 128, 255, 255};
        const TextureUploadRegion region{0, 0, 0, 1, vk::Extent3D(1, 1, 1), 0, 0};
        const TextureUpload upload{
            std::as_bytes(std::span<const uint8_t>(kFlatNormal)),
            std::span<const TextureUploadRegion>(&region, 1)};
        TextureDesc desc{};
        desc.extent      = vk::Extent3D(1, 1, 1);
        desc.arrayLayers = 1;
        desc.format      = vk::Format::eR8G8B8A8Unorm;
        desc.filter      = vk::Filter::eNearest;
        defaultNormal_   = buildTextureGPU(upload, desc);
    }
    return *defaultNormal_;
}

const TextureGPU& ResourceRegistry::defaultEnvironment() const {
    if (!defaultEnvironment_) {
        // 1x1 black cube: six faces in Vulkan order (+X, -X, +Y, -Y, +Z, -Z).
        constexpr std::array<uint8_t, 24> kBlackFaces = {
            0, 0, 0, 255,
            0, 0, 0, 255,
            0, 0, 0, 255,
            0, 0, 0, 255,
            0, 0, 0, 255,
            0, 0, 0, 255,
        };
        const TextureUploadRegion region{0, 0, 0, 6, vk::Extent3D(1, 1, 1), 0, 0};
        const TextureUpload upload{
            std::as_bytes(std::span<const uint8_t>(kBlackFaces)),
            std::span<const TextureUploadRegion>(&region, 1)};
        TextureDesc desc{};
        desc.extent      = vk::Extent3D(1, 1, 1);
        desc.arrayLayers = 6;
        desc.flags      |= vk::ImageCreateFlagBits::eCubeCompatible;
        desc.format      = vk::Format::eR8G8B8A8Srgb;
        desc.filter      = vk::Filter::eLinear;
        defaultEnvironment_ = buildTextureGPU(upload, desc);
    }
    return *defaultEnvironment_;
}

void ResourceRegistry::unregister(uint32_t id) {
    meshes_.erase(id);
    textures_.erase(id);
}

}  // namespace resource
