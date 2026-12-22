#pragma once

#include <cstdint>
#include <glm/glm.hpp>
#include "render/frame/render_settings.hpp"

namespace render {

// Layout is shared with shaders/raster/shader.slang — keep member order and
// alignment in sync with the shader block.
struct UniformBufferObject {
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
    alignas(16) glm::vec4 camPos;
    alignas(16) LightingSettings     light;
    alignas(16) uint32_t  feaureMask;
};

static_assert(sizeof(UniformBufferObject) == 208, "UBO layout drifted from the slang shader");



}  // namespace render
