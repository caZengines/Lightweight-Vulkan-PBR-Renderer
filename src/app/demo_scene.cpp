#include "app/demo_scene.hpp"

#include "app/config.hpp"
#include "platform/log.hpp"
#include "resource/gpu/texturegpu.hpp"
#include "resource/import/gltf_importer.hpp"
#include "render/material/material.hpp"
#include "render/material/material_registry.hpp"
#include "resource/gpu/sampler.hpp"
#include "resource/data/vertex.hpp"
#include "resource/asset/asset_registry.hpp"
#include "resource/asset/resource_registry.hpp"
#include "resource/import/texture_importer.hpp"
#include "resource/gpu/upload_queue.hpp"
#include "scene/scene.hpp"
#include "scene/skybox.hpp"
#include "vulkan/vulkan.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace app {

DemoScene::DemoScene(const Config& config, scene::Scene& scene)
    : config_(config), scene_(scene) {}

void DemoScene::build(const Sampler& albedoSampler, const Sampler& normalSampler,
                      resource::AssetRegistry& assets, resource::ResourceRegistry& registry,
                      resource::UploadQueue& queue, render::MaterialRegistry& materials, VmaAllocator alloc) {

    buildglTFdemo(albedoSampler, normalSampler, assets, registry, queue, materials, alloc);
}

void DemoScene::buildglTFdemo(const Sampler& albedoSampler, const Sampler& normalSampler,
                              resource::AssetRegistry& assets, resource::ResourceRegistry& registry,
                              resource::UploadQueue& queue, render::MaterialRegistry& materials, VmaAllocator alloc) {
    // --- glTF scene: one SceneObject per primitive, one Material per glTF
    // material. Geometry is imported in local space with the node hierarchy
    // collapsed into GltfPrimitive::world; that matrix rides in the (single)
    // instance placement, leaving the object transform at identity.
    const resource::GltfScene imported = resource::GltfSceneImporter::load(config_.modelPath);

    // --- load skybox: cube environment plus the shared unit cube geometry ---
    const bool hasSkybox = std::ranges::all_of(
        config_.skyboxPaths, [](const std::string& path) { return !path.empty(); });
    if (hasSkybox) {
        resource::TextureDesc desc{};
        desc.format = vk::Format::eR8G8B8A8Srgb;
        scene::Skybox skybox{};
        std::array<std::string, 6> faceArray;
        std::copy(config_.skyboxPaths.begin(), config_.skyboxPaths.end(), faceArray.begin());
        skybox.environment = assets.loadCubemap(faceArray, desc);
        skybox.cubeMesh = assets.loadMeshData("<skybox>#cube", scene_.skyboxCubeMeshData());
        scene_.setSkybox(std::move(skybox));
    }

    // The registry owns every material: the first entry is the fallback for
    // primitives without a material, glTF material i is registered at index
    // i + 1 (ids follow creation order).
    std::vector<render::Material*> materialsByIndex;
    materialsByIndex.reserve(imported.materials.size() + 1);
    materialsByIndex.emplace_back(&materials.create(
        render::Material::SlotHandles{},
        render::Material::ClearcoatHandles{},
        resource::MaterialData{},
        albedoSampler, normalSampler, registry, alloc));
    for (const resource::MaterialData& data : imported.materials) {
        // Slot handles are gathered in a loop over the same enum the shader
        // indexes its arrays with.
        render::Material::SlotHandles handles{};
        for (size_t slot = 0; slot < resource::kMaterialSlotCount; ++slot) {
            handles[slot] = resolveSlotTexture(imported, data,
                                               static_cast<resource::MaterialTextureSlot>(slot),
                                               assets);
        }

        render::Material::ClearcoatHandles clearcoatHandles{};
        if (data.extensions && data.extensions->clearcoat &&
            data.extensions->clearcoat->factor > 0.0f) {
            const resource::ClearcoatData& clearcoat = *data.extensions->clearcoat;
            for (size_t slot = 0; slot < clearcoatHandles.size(); ++slot) {
                clearcoatHandles[slot] =
                    resolveTexture(imported, clearcoat.slots[slot], false, assets);
            }
        }

        materialsByIndex.emplace_back(&materials.create(
            std::move(handles), std::move(clearcoatHandles), data,
            albedoSampler, normalSampler, registry, alloc));
    }

    glm::mat4 placement = glm::scale(glm::mat4(1.0f), glm::vec3(1.f, 1.f, 1.f));
    // glm::mat4 translate = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f));
    // placement *= translate;

    size_t totalVertices = 0;
    for (size_t i = 0; i < imported.primitives.size(); ++i) {
        const resource::GltfPrimitive& prim = imported.primitives[i];
        const glm::mat4 modelMatrix = placement * prim.world;

        totalVertices += prim.mesh.vertices().size();

        const std::string key = config_.modelPath + "#prim" + std::to_string(i);
        auto meshHandle = assets.loadMeshData(key, prim.mesh);

        render::Material* material =
            prim.materialIndex < imported.materials.size()
                ? materialsByIndex[prim.materialIndex + 1]
                : materialsByIndex[0];
        // aabbCenter is mesh-local; SceneObject derives one world center per
        // instance from the instance matrices at setInstances() time.
        auto object = std::make_shared<scene::SceneObject>(meshHandle, prim.aabbCenter, material, registry);
        std::vector<resource::InstanceData> instances(1);
        instances[0].model = modelMatrix;
        object->setInstances(queue, std::move(instances));
        scene_.addObject(std::move(object));
    }

    platform::LogLocator::get().write(platform::LogLevel::Info,
        "DemoScene: '" + config_.modelPath + "': " +
        std::to_string(imported.primitives.size()) + " primitives, " +
        std::to_string(imported.materials.size()) + " materials, " +
        std::to_string(totalVertices) + " vertices");
}

resource::AssetHandle DemoScene::resolveSlotTexture(
    const resource::GltfScene& imported,
    const resource::MaterialData& material,
    resource::MaterialTextureSlot slot,
    resource::AssetRegistry& assets) const {
    // Base color/emissive are colors (sRGB); the rest are data (linear).
    const bool colorMap = slot == resource::MaterialTextureSlot::BaseColor ||
                          slot == resource::MaterialTextureSlot::Emissive;
    return resolveTexture(imported, material.slots[static_cast<size_t>(slot)],
                          colorMap, assets);
}

resource::AssetHandle DemoScene::resolveTexture(
    const resource::GltfScene& imported,
    const resource::TextureSlot& textureSlot,
    bool srgb,
    resource::AssetRegistry& assets) const {
    if (textureSlot.texture < 0 ||
        static_cast<size_t>(textureSlot.texture) >= imported.textures.size()) {
        return {};  // Material maps an empty handle to its default texture.
    }
    const resource::TextureSource& source =
        imported.textures[static_cast<size_t>(textureSlot.texture)];
    if (!source.valid) {
        return {};
    }

    const vk::Format format = srgb ? vk::Format::eR8G8B8A8Srgb
                                   : vk::Format::eR8G8B8A8Unorm;

    resource::TextureDesc desc{};
    desc.format = format;
    desc.filter = vk::Filter::eLinear;

    if (!source.embedded) {
        return assets.loadImage(source.uri, desc);
    }
    resource::ImageData image =
        resource::TextureImporter::loadFromMemory(source.bytes.data(), source.bytes.size());
    const std::string key = config_.modelPath + "#img" + std::to_string(source.image);
    return assets.loadImageData(key, image, desc);
}

}  // namespace app
