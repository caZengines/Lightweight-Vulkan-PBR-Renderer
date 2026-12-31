#include "scene/scene.hpp"
#include "platform/log.hpp"
#include "resource/data/mesh_data.hpp"
#include "resource/data/vertex.hpp"
#include "scene/primitive_batching.hpp"
#include "render/material/material.hpp"
#include <algorithm>
#include <optional>
#include <type_traits>

namespace scene {

namespace  {

resource::MeshData makeSkyboxCubeMeshData() {
    std::vector<resource::Vertex> vertices;
    vertices.reserve(8);

    auto addVertex = [&vertices](float x, float y, float z) {
        resource::Vertex vertex{};
        vertex.pos = {x, y, z};
        vertices.emplace_back(vertex);
    };
    addVertex(-1.0f, -1.0f, -1.0f); // 0
    addVertex( 1.0f, -1.0f, -1.0f); // 1
    addVertex( 1.0f,  1.0f, -1.0f); // 2
    addVertex(-1.0f,  1.0f, -1.0f); // 3

    addVertex(-1.0f, -1.0f,  1.0f); // 4
    addVertex( 1.0f, -1.0f,  1.0f); // 5
    addVertex( 1.0f,  1.0f,  1.0f); // 6
    addVertex(-1.0f,  1.0f,  1.0f); // 7

    // 36 indices, outward-facing winding
    std::vector<uint32_t> indices = {
        // -Z
        0, 2, 1, 0, 3, 2,
        // +Z
        4, 5, 6, 4, 6, 7,
        // -X
        0, 4, 7, 0, 7, 3,
        // +X
        1, 2, 6, 1, 6, 5,
        // -Y
        0, 1, 5, 0, 5, 4,
        // +Y
        3, 7, 6, 3, 6, 2
    };

    return resource::MeshData{std::move(vertices), std::move(indices)};
}
} // namespace

Scene::Scene() : skyboxCubeMeshData_(makeSkyboxCubeMeshData()) {}

Scene::~Scene() {
    objects_.clear();
    lights_.clear();
    cachedItems_.clear();
    sceneLightId = 1;
    skybox_ = std::nullopt;
}

void Scene::addObject(std::shared_ptr<SceneObject> object) {
    objects_.emplace_back(std::move(object));
    itemsDirty_ = true;
}

Light& Scene::addLight(Light light) {
    light.lightId = sceneLightId++;
    lights_.emplace_back(std::move(light));
    return lights_.back();
}

bool   Scene::removeLight(uint32_t id) {
    auto remove = std::erase_if(lights_, [id](const auto& l){
        return l.lightId == id;
    });
    return remove > 0;
}

Light* Scene::findLight(uint32_t id) {
    auto it = std::ranges::find_if(lights_, [id](const auto& l){
        return l.lightId == id;
    });
    if (it == lights_.end()) return nullptr;
    return &*it;
}

const Light* Scene::findLight(uint32_t id) const {
    auto it = std::ranges::find_if(lights_, [id](const auto& l){
        return l.lightId == id;
    });
    if (it == lights_.end()) return nullptr;
    return &*it;
}

std::span<const render::GpuLight> Scene::collectLights() const {
    // Mutable light references may survive between frames. Reuse CPU storage
    // and let each frame slot compare only the fields visible to the shader.
    packedLights_.clear();
    packedLights_.reserve(render::kMaxLights);
    for (const auto& light : lights_) {
        if (!light.enabled) continue;
        if (packedLights_.size() == render::kMaxLights) {
            if (!lightLimitExceeded_) {
                platform::LogLocator::get().write(platform::LogLevel::Warning,
                    "Forward light limit exceeded; ignoring additional enabled lights");
                lightLimitExceeded_ = true;
            }
            return packedLights_;
        }
        auto& dst = packedLights_.emplace_back();
        visitLight(light, [&](const auto& src) {
            using T = std::remove_cvref_t<decltype(src)>;
            if constexpr (T::type == LightType::Point) {
                dst.positionType = glm::vec4(src.transform.position, 1.0f);
                dst.energy = glm::vec4(src.color * src.intensity, src.range);
            } else {
                const glm::mat4 rotation = Transform{.rotation = src.transform.rotation}.toMatrix();
                if constexpr (T::type == LightType::Directional) {
                    dst.axisX = rotation[2]; // Local -Z is the direction of travel.
                    dst.energy = glm::vec4(src.color * src.irradiance, 0.0f);
                } else {
                    dst.positionType = glm::vec4(src.transform.position, 2.0f);
                    dst.energy = glm::vec4(src.color * src.radiance, src.twoSided ? 1.0f : 0.0f);
                    dst.axisX = rotation[0] * std::max(src.halfWidth, 0.0f);
                    dst.axisY = rotation[1] * std::max(src.halfHeight, 0.0f);
                }
            }
        });
    }
    lightLimitExceeded_ = false;
    return packedLights_;
}

bool Scene::isValid() {
    return !objects_.empty() || !cachedItems_.empty() || !lights_.empty();
}

void Scene::clear() {
    objects_.clear();
    lights_.clear();
    cachedItems_.clear();
    sceneLightId = 1;
    skybox_ = std::nullopt;
    itemsDirty_ = true;
    platform::LogLocator::get().write(platform::LogLevel::Info, "[scene] scene cleaned");
}

std::span<const render::RenderItem> Scene::collectRenderItems() const {
    if (itemsDirty_) {
        cachedItems_.clear();
        size_t itemCount = 0;
        for (const auto& object : objects_) {
            itemCount += object->instanceCount();
        }
        cachedItems_.reserve(itemCount);

        for (const auto& object : objects_) {
            const uint32_t instanceCount = object->instanceCount();
            if (instanceCount == 0) continue;

            if (object->material().isBlend()) {
                // Blend draws are one instance each: the renderer reorders them
                // every frame by their world centers, which is only possible if
                // each instance is its own RenderItem.
                for (uint32_t i = 0; i < instanceCount; ++i) {
                    cachedItems_.emplace_back(render::RenderItem{
                        .mesh          = &object->mesh(),
                        .material      = &object->material(),
                        .instances     = &object->instanceBuffer(),
                        .firstInstance = i,
                        .instanceCount = 1,
                        .worldCenter   = object->instanceWorldCenter(i),
                    });
                }
            } else {
                cachedItems_.emplace_back(render::RenderItem{
                    .mesh          = &object->mesh(),
                    .material      = &object->material(),
                    .instances     = &object->instanceBuffer(),
                    .firstInstance = 0,
                    .instanceCount = instanceCount,
                    .worldCenter   = object->averageWorldCenter(),
                });
            }
        }
        batchRenderItems(cachedItems_);
        itemsDirty_ = false;
    }
    return cachedItems_;
}

}  // namespace scene
