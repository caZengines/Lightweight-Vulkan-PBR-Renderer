#pragma once

#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "render/frame/render_item.hpp"  // the layer contract; Vulkan-free by design
#include "resource/data/mesh_data.hpp"
#include "scene/light.hpp"
#include "render/frame/gpu_light.hpp"
#include "scene/scene_object.hpp"
#include "scene/skybox.hpp"

namespace scene {

// Owns the drawables and produces the render layer's draw list. Zero
// Vulkan/GLFW types: the product is render::RenderItem, a flat POD holding
// mesh/material/instance-stream handles only.
class Scene {
public:
    Scene();
    ~Scene();
    void addObject(std::shared_ptr<SceneObject> object);

    Light& addLight(Light light);    
    bool   removeLight(uint32_t id);
    Light* findLight(uint32_t id);
    const Light* findLight(uint32_t id) const;
    // The returned span is valid until the next collection.
    [[nodiscard]] std::span<const render::GpuLight> collectLights() const;

    void setSkybox(std::optional<Skybox> skybox) { skybox_ = std::move(skybox); }

    // Marks the cached draw list stale. Call after mutating an object that is
    // already in the scene (setInstances / setTransform): the cache holds
    // pointers to the object's instance buffer and its snapshotted centers.
    void invalidateItems() noexcept { itemsDirty_ = true; }

    bool isValid();
    void clear();

    // One RenderItem per drawable object for opaque materials, and one per
    // instance for blend materials (so the renderer can sort transparent
    // instances back-to-front). Returns a view into an internal cache that is
    // rebuilt only after addObject / invalidateItems — no per-frame allocation;
    // valid until the next scene mutation.
    [[nodiscard]] std::span<const render::RenderItem> collectRenderItems() const;

    [[nodiscard]] const std::vector<std::shared_ptr<SceneObject>>& objects() const { return objects_; }
    [[nodiscard]] const std::vector<Light>& lights() const noexcept { return lights_; }
    [[nodiscard]] std::vector<Light>&       lights()       noexcept { return lights_; } 

    const resource::MeshData& skyboxCubeMeshData() const noexcept {
        return skyboxCubeMeshData_;
    }
    [[nodiscard]] const std::optional<Skybox>& skybox() const noexcept { return skybox_; }

private:
    uint32_t sceneLightId = 1;
    std::vector<std::shared_ptr<SceneObject>> objects_{};
    std::vector<Light>                        lights_{};
    mutable std::vector<render::GpuLight>      packedLights_;
    mutable bool lightLimitExceeded_ = false;
    resource::MeshData                        skyboxCubeMeshData_{};
    std::optional<Skybox>                     skybox_{std::nullopt};

    mutable std::vector<render::RenderItem> cachedItems_{};
    mutable bool itemsDirty_ = true;
};

}  // namespace scene
