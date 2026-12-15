#pragma once

#include <vulkan/vulkan.hpp>
namespace resource {
class MeshGPU;
} // namespace resource

namespace render {

struct SkyboxView {
    const resource::MeshGPU* cubeMesh = nullptr;  // non-owning; scene handle keeps it alive
    float                    intensity       = 1.0f;
    float                    rotationRadians = 0.0f;

    [[nodiscard]] bool valid() const noexcept { return cubeMesh != nullptr; }
};

}  // namespace render
