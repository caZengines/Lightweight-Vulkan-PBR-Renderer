#include "scene/scene.hpp"
#include "platform/log.hpp"
#include "resource/data/mesh_data.hpp"
#include "resource/data/vertex.hpp"
#include "scene/primitive_batching.hpp"
#include "render/material/material.hpp"
#include <optional>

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
    cachedItems_.clear();
    skybox_ = std::nullopt;
}

void Scene::addObject(std::shared_ptr<SceneObject> object) {
    objects_.emplace_back(std::move(object));
    itemsDirty_ = true;
}

bool Scene::isValid() {
    return !objects_.empty() || !cachedItems_.empty();
}

void Scene::clear() {
    objects_.clear();
    cachedItems_.clear();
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
