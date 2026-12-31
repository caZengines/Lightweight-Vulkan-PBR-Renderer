#pragma once
#include "resource/asset/resource_registry.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace resource {

// ---------------------------------------------------------------------------
// AssetRegistry — path-keyed asset cache with refcounting.
// loadMesh/loadImage return AssetHandle; duplicate loads of
// the same path reuse the cached GPU asset (uploaded once). find* returns a
// null handle when the path was never loaded (Null Object semantics — the
// render layer falls back to the registry's built-in default textures).
//
// Ownership: the registry owns the path→id mapping and the per-id reference
// counts. It does not own CPU payloads (imported data is transient) or GPU
// resources (owned by ResourceRegistry, unloaded when the last handle is
// released). AssetRegistry must outlive every handle it minted (App declares it
// before the material/scene members).
// ---------------------------------------------------------------------------
class AssetRegistry {
    public:
        explicit AssetRegistry(ResourceRegistry& registry) : registry_(registry) {}
        AssetRegistry(const AssetRegistry&) = delete;
        AssetRegistry& operator=(const AssetRegistry&) = delete;

        // Load (or fetch cached) mesh. Throws on import errors.
        AssetHandle loadMesh(const std::string& path);

        // Get-or-load a texture from an image file. The cache key includes the
        // creation policy (image type/format/filter/layers/mip generation), so
        // the same file can exist in different forms side by side.
        AssetHandle loadImage(const std::string& path, const TextureDesc& desc);

        // Convert once on a cache miss. Only the finished cube is retained.
        AssetHandle loadHdrCubemap(const std::string& path, const PanoramaConverter& convert);

        // Get-or-load a cubemap from six face files in order
        // (+X, -X, +Y, -Y, +Z, -Z). The cached texture is forced to six
        // cube-compatible layers; the faces must be identical squares.
        AssetHandle loadCubemap(const std::array<std::string, 6>& facePaths,
                                const TextureDesc& desc);

        // Get-or-load from CPU data the caller already imported — for formats
        // that yield multiple meshes per file (glTF scenes). The cache key is
        // caller-defined (e.g. "model.gltf#prim3"); on a miss the registry
        // uploads `data` through ResourceRegistry under that key. `data` is
        // left untouched on a cache hit.
        AssetHandle loadMeshData(const std::string& cacheKey, const MeshData& data);

        // Get-or-load a texture from decoded CPU pixels; same cache rules as
        // loadImage, with a caller-defined location part of the key
        // (e.g. "model.gltf#img7").
        AssetHandle loadImageData(const std::string& cacheKey, const ImageData& image,
                                  const TextureDesc& desc);

        // Non-throwing lookups — empty handle when missing.
        AssetHandle findMesh(const std::string& path);

        // Refcounting (called by AssetHandle).
        void retain(uint32_t id);
        // last reference → unload from ResourceRegistry
        void release(uint32_t id);

    private:
        static std::string imageKey(const std::string& path, const TextureDesc& desc);
        static std::string cubemapKey(const std::array<std::string, 6>& facePaths,
                                      const TextureDesc& desc);

        std::unordered_map<std::string, uint32_t> paths_;     // key → id
        std::unordered_map<uint32_t, std::string> pathById_;  // id → path (for unload)
        std::unordered_map<uint32_t, uint32_t>    refCounts_; // id → strong count
        ResourceRegistry& registry_;
};

}  // namespace resource
