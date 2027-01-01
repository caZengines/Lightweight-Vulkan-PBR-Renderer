#include "resource/asset/resource_registry.hpp"

#include "resource/asset/asset_registry.hpp"
#include "resource/gpu/texturegpu.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <algorithm>
#include <array>
#include <glm/gtc/packing.hpp>
#include <vector>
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
    auto gpu = buildTextureGPU(image, desc);
    const uint32_t id = nextId_++;
    textures_[id] = std::move(gpu);
    return id;
}

std::unique_ptr<TextureGPU> ResourceRegistry::buildTextureGPU(const ImageData& image,
                                                              const TextureDesc& desc) const {
    const auto format = image.format();
    const auto bpp = bytesPerPixel(format);
    auto bytes = image.bytes();
    if (bpp == 0 || image.empty() || !image.width() || !image.height() ||
        bytes.size() / bpp != static_cast<uint64_t>(image.width()) * image.height() ||
        bytes.size() % bpp != 0) {
        throw std::invalid_argument("Texture upload: invalid RGBA dimensions or byte count");
    }

    std::vector<uint16_t> half;
    if (format == PixelFormat::RGBA32F && desc.format == vk::Format::eR16G16B16A16Sfloat) {
        const auto& pixels = image.pixels<float>();
        half.reserve(pixels.size());
        for (float value : pixels) {
            // Keep HDR highlights finite in binary16.
            half.emplace_back(glm::packHalf1x16(std::clamp(value, -65504.0f, 65504.0f)));
        }
        bytes = std::as_bytes(std::span{half});
    } else if (desc.format != vk::Format(toVkFormat(format)) &&
               !(format == PixelFormat::RGBA8 && desc.format == vk::Format::eR8G8B8A8Srgb)) {
        throw std::invalid_argument("Texture upload: incompatible CPU and GPU formats");
    }
    TextureDesc imageDesc = desc;
    imageDesc.imageType   = vk::ImageType::e2D;
    imageDesc.extent      = vk::Extent3D(image.width(), image.height(), 1);
    imageDesc.arrayLayers = 1;

    const TextureUploadRegion region{
        0, 0, 0, 1, vk::Extent3D(image.width(), image.height(), 1), 0, 0};
    const TextureUpload upload{
        bytes,
        std::span<const TextureUploadRegion>(&region, 1)};
    return buildTextureGPU(upload, imageDesc);
}

uint32_t ResourceRegistry::createEnvironment(const ImageData& panorama,
                                              const PanoramaConverter& convert) {
    if (!convert || panorama.format() != PixelFormat::RGBA32F || panorama.width() < 4 ||
        panorama.width() != 2ull * panorama.height()) {
        throw std::invalid_argument("Expected a 2:1 RGBA32F panorama and a cube converter");
    }
    constexpr auto format = vk::Format::eR16G16B16A16Sfloat;
    constexpr auto features = vk::FormatFeatureFlagBits::eSampledImage |
                              vk::FormatFeatureFlagBits::eSampledImageFilterLinear |
                              vk::FormatFeatureFlagBits::eStorageImage;
    if ((rhiFactory_.formatProperties(format).optimalTilingFeatures & features) != features) {
        throw std::runtime_error("HDR cubemap requires RGBA16F storage and linear filtering");
    }

    TextureDesc desc{};
    desc.format = format;
    desc.generateMips = false;
    desc.usages = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst;
    const auto source = buildTextureGPU(panorama, desc);

    const uint32_t side = panorama.width() / 4;
    desc.extent = vk::Extent3D(side, side, 1);
    desc.arrayLayers = 6;
    desc.flags = vk::ImageCreateFlagBits::eCubeCompatible;
    desc.generateMips = true;
    desc.usages |= vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eTransferSrc;
    auto cube = createStorageTexture(desc);
    convert(*source, cube->image(), side);
    uploadQueue_.finishComputedImage(cube->image(), cube->desc());
    const uint32_t id = nextId_++;
    textures_[id] = std::move(cube);
    return id;
}

std::unique_ptr<TextureGPU> ResourceRegistry::buildTextureGPU(const TextureUpload& upload,
                                                              const TextureDesc& desc) const {
    return std::unique_ptr<TextureGPU>(new TextureGPU{allocator_, uploadQueue_, rhiFactory_, desc, upload});
}

std::unique_ptr<TextureGPU> ResourceRegistry::createStorageTexture(const TextureDesc& desc) const {
    if (!(desc.usages & vk::ImageUsageFlagBits::eStorage)) {
        throw std::invalid_argument("Storage texture requires storage usage");
    }
    return std::unique_ptr<TextureGPU>(new TextureGPU(allocator_, rhiFactory_, desc));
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
