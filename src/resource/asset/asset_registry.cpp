#include "resource/asset/asset_registry.hpp"

#include "resource/data/cubemap_data.hpp"
#include "resource/import/mesh_importer.hpp"
#include "resource/import/texture_importer.hpp"
#include "platform/log.hpp"

#include <span>
#include <vector>

namespace {
    using log = platform::LogLocator;
}

namespace resource {

AssetHandle AssetRegistry::loadMesh(const std::string& path) {
    auto it = paths_.find(path);
    if (it != paths_.end()) {
        ++refCounts_[it->second];
        log::get().write(platform::LogLevel::Info,
            "AssetRegistry: mesh cache hit: " + path);
        return AssetHandle(this, it->second);
    }

    MeshData data = MeshImporter::load(path);
    const uint32_t id = registry_.createMeshGPU(data);
    paths_[path] = id;
    pathById_[id] = path;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: imported mesh: " + path + " (" +
        std::to_string(data.vertices().size()) + " vertices, " +
        std::to_string(data.indices().size()) + " indices)");
    return AssetHandle(this, id);
}

AssetHandle AssetRegistry::loadMeshData(const std::string& cacheKey, const MeshData& data) {
    auto it = paths_.find(cacheKey);
    if (it != paths_.end()) {
        ++refCounts_[it->second];
        log::get().write(platform::LogLevel::Info,
            "AssetRegistry: mesh cache hit: " + cacheKey);
        return AssetHandle(this, it->second);
    }

    const uint32_t id = registry_.createMeshGPU(data);
    paths_[cacheKey] = id;
    pathById_[id] = cacheKey;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: imported mesh: " + cacheKey + " (" +
        std::to_string(data.vertices().size()) + " vertices, " +
        std::to_string(data.indices().size()) + " indices)");
    return AssetHandle(this, id);
}

AssetHandle AssetRegistry::loadImage(const std::string& path, const TextureDesc& desc) {
    const std::string key = imageKey(path, desc);
    auto it = paths_.find(key);
    if (it != paths_.end()) {
        ++refCounts_[it->second];
        log::get().write(platform::LogLevel::Info,
            "AssetRegistry: image cache hit: " + key);
        return AssetHandle(this, it->second);
    }

    ImageData image = TextureImporter::load(path);
    const uint32_t id = registry_.createTextureGPU(image, desc);
    paths_[key] = id;
    pathById_[id] = key;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: imported image: " + key + " (" +
        std::to_string(image.width()) + "x" + std::to_string(image.height()) + ")");
    return AssetHandle(this, id);
}

AssetHandle AssetRegistry::loadHdrCubemap(const std::string& path, const PanoramaConverter& convert) {
    const std::string key = "hdr-cube|" + path;
    if (auto it = paths_.find(key); it != paths_.end()) {
        retain(it->second);
        return AssetHandle(this, it->second);
    }
    const auto image = TextureImporter::loadHDR(path);
    const uint32_t id = registry_.createEnvironment(image, convert);
    paths_[key] = id;
    pathById_[id] = key;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: converted HDR panorama " + path + " (" +
        std::to_string(image.width()) + "x" + std::to_string(image.height()) +
        " -> RGBA16F cube, face size " + std::to_string(image.width() / 4) + ")");
    return AssetHandle(this, id);
}

AssetHandle AssetRegistry::loadCubemap(const std::array<std::string, 6>& facePaths,
                                      const TextureDesc& desc) {
    TextureDesc cubeDesc = desc;
    cubeDesc.imageType   = vk::ImageType::e2D;
    cubeDesc.arrayLayers = 6;
    cubeDesc.flags      |= vk::ImageCreateFlagBits::eCubeCompatible;
    const std::string key = cubemapKey(facePaths, cubeDesc);

    auto it = paths_.find(key);
    if (it != paths_.end()) {
        ++refCounts_[it->second];
        log::get().write(platform::LogLevel::Info,
            "AssetRegistry: cubemap cache hit: " + key);
        return AssetHandle(this, it->second);
    }

    CubemapData cubemap = TextureImporter::loadCubemap(facePaths);
    cubeDesc.extent = vk::Extent3D(cubemap.width(), cubemap.height(), 1);

    const auto pixels = cubemap.flatten();
    const TextureUploadRegion region{
        0, 0, 0, 6, vk::Extent3D(cubemap.width(), cubemap.height(), 1), 0, 0};
    const TextureUpload upload{
        pixels,
        std::span<const TextureUploadRegion>(&region, 1)};
    const uint32_t id = registry_.createTextureGPU(upload, cubeDesc);
    paths_[key] = id;
    pathById_[id] = key;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: imported cubemap: " + key + " (" +
        std::to_string(cubemap.width()) + "x" + std::to_string(cubemap.height()) +
        "x6)");
    return AssetHandle(this, id);
}

AssetHandle AssetRegistry::loadImageData(const std::string& cacheKey, const ImageData& image,
                                        const TextureDesc& desc) {
    const std::string key = imageKey(cacheKey, desc);
    auto it = paths_.find(key);
    if (it != paths_.end()) {
        ++refCounts_[it->second];
        log::get().write(platform::LogLevel::Info,
            "AssetRegistry: image cache hit: " + key);
        return AssetHandle(this, it->second);
    }

    const uint32_t id = registry_.createTextureGPU(image, desc);
    paths_[key] = id;
    pathById_[id] = key;
    refCounts_[id] = 1;
    log::get().write(platform::LogLevel::Info,
        "AssetRegistry: imported image: " + key + " (" +
        std::to_string(image.width()) + "x" + std::to_string(image.height()) + ")");
    return AssetHandle(this, id);
}

std::string AssetRegistry::imageKey(const std::string& path, const TextureDesc& desc) {
    return path + '|' + std::to_string(static_cast<uint32_t>(desc.imageType)) +
           '|' + std::to_string(static_cast<uint32_t>(desc.format)) +
           '|' + std::to_string(static_cast<uint32_t>(desc.filter)) +
           '|' + std::to_string(desc.arrayLayers) +
           '|' + std::to_string(desc.mipLevels) +
           '|' + (!!(desc.flags & vk::ImageCreateFlagBits::eCubeCompatible) ? "1" : "0") +
           '|' + (desc.generateMips ? "1" : "0");
}

std::string AssetRegistry::cubemapKey(const std::array<std::string, 6>& facePaths,
                                     const TextureDesc& desc) {
    std::string location = "cubemap";
    for (const std::string& path : facePaths) {
        location += '|';
        location += std::to_string(path.size());
        location += ':';
        location += path;
    }
    return imageKey(location, desc);
}

AssetHandle AssetRegistry::findMesh(const std::string& path) {
    auto it = paths_.find(path);
    if (it == paths_.end()) {
        return AssetHandle();  // Null Object — empty handle
    }
    ++refCounts_[it->second];
    return AssetHandle(this, it->second);
}

void AssetRegistry::retain(uint32_t id) {
    ++refCounts_[id];
}

void AssetRegistry::release(uint32_t id) {
    auto it = refCounts_.find(id);
    if (it == refCounts_.end()) {
        // Double release / release after an explicit unload — ignore.
        return;
    }
    if (--it->second <= 0) {
        refCounts_.erase(it);
        registry_.unregister(id);
        auto p = pathById_.find(id);
        if (p != pathById_.end()) {
            paths_.erase(p->second);
            pathById_.erase(p);
            log::get().write(platform::LogLevel::Info,
                "AssetRegistry: unloaded asset id=" + std::to_string(id));
        }
    }
}

}  // namespace resource
