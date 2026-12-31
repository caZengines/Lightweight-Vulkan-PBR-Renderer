#pragma once

#include <cstdint>
#include <glm/glm.hpp>

namespace render {

inline constexpr uint32_t kMaxLights = 64;

// World-space StructuredBuffer element shared with lights.slang.
struct alignas(16) GpuLight {
    glm::vec4 positionType{}; // w: directional = 0, point = 1, rectangle = 2
    glm::vec4 energy{};       // RGB times strength; w: point range or rectangle sidedness
    glm::vec4 axisX{};        // direction to source or rectangle half-axis
    glm::vec4 axisY{};        // rectangle half-axis

    bool operator==(const GpuLight&) const = default;
};
static_assert(sizeof(GpuLight) == 64);

}  // namespace render
