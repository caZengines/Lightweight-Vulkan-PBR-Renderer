#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>

namespace render {

// Layout is shared with shaders/raster/shader.slang — keep member order and
// alignment in sync with the shader block.
struct UniformBufferObject {
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
    alignas(16) glm::vec4 camPos;
    alignas(16) uint32_t  featureMask{0};
    uint32_t lightCount{0};
    float environmentIntensity = 1.0f;
    float environmentRotation = 0.0f;
    uint32_t debugView = 0;
};
static_assert(offsetof(UniformBufferObject, lightCount) == 148);

static_assert(offsetof(UniformBufferObject, debugView) == 160);
static_assert(sizeof(UniformBufferObject) == 176, "UBO layout drifted from the slang shader");



}  // namespace render
