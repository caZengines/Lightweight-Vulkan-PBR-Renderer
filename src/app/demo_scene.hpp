#pragma once

#include "rhi/memory/vma_allocator.hpp"
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>

#include "render/frame/frame_uniforms.hpp"
#include "resource/asset/asset_handle.hpp"
#include "resource/import/gltf_importer.hpp"

class Sampler;

namespace scene {
class Scene;
}  // namespace scene

namespace resource {
class AssetLibrary;
class ResourceRegistry;
class UploadQueue;
}  // namespace resource

namespace render {
class MaterialRegistry;
}  // namespace render

namespace app {

struct Config;

// Demo content: creates the scene objects and the material data. Materials are
// owned by render::MaterialRegistry (the render layer's single material owner),
// so this class keeps no material list of its own.
class DemoScene {
public:
    DemoScene(const Config& config, scene::Scene& scene);

    // Loads assets, registers one material per glTF material plus a fallback,
    // and creates one SceneObject per primitive. The resource services and
    // samplers are composition-root pieces shared by all content.
    void build(const Sampler& albedoSampler, const Sampler& normalSampler,
               resource::AssetLibrary& assets, resource::ResourceRegistry& registry,
               resource::UploadQueue& queue, render::MaterialRegistry& materials, VmaAllocator alloc);

    [[nodiscard]] const render::FrameParams& frameParams() const { return frameParams_; }

private:
    // glTF scene content: one SceneObject per primitive, one Material per
    // glTF material. The first registered material is the fallback for
    // primitives without one. Textures resolve through the asset library, so
    // shared textures upload once.
    void buildglTFdemo(const Sampler& albedoSampler, const Sampler& normalSampler,
                       resource::AssetLibrary& assets, resource::ResourceRegistry& registry,
                       resource::UploadQueue& queue, render::MaterialRegistry& materials, VmaAllocator alloc);

    // Resolves one material texture slot to an asset handle; empty handle
    // when the slot has no usable texture (Material falls back to the
    // built-in default textures).
    [[nodiscard]] resource::AssetHandle resolveSlotTexture(
        const resource::GltfScene& imported,
        const resource::MaterialData& material,
        resource::MaterialTextureSlot slot,
        resource::AssetLibrary& assets) const;

    // Resolves one texture reference independently of the base slot enum.
    // srgb selects the color-space format; clearcoat maps are always linear.
    [[nodiscard]] resource::AssetHandle resolveTexture(
        const resource::GltfScene& imported,
        const resource::TextureSlot& slot,
        bool srgb,
        resource::AssetLibrary& assets) const;

    const Config& config_;
    scene::Scene& scene_;

    render::FrameParams frameParams_{};
};

}  // namespace app