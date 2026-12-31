#pragma once
#include "scene/transform.hpp"
#include <glm/glm.hpp>

namespace scene {

enum class LightType { Directional, Point, AreaRect };

// Direction and area lights use local -Z as their emission/normal axis.
// irradiance, only direction, no distance attenuation
struct DirectionLight {
    Transform transform{}; // Only use transform.rotation; rays travel along local -Z
    glm::vec3 color{1.0f};
    float irradiance{100.0f}; // W/m^2, Plane irradiance perpendicular to the direction of light rays
    static constexpr LightType type{LightType::Directional};
};

// intensity
struct PointLight {
    Transform transform{}; // Only use transform.position; emits in all directions
    glm::vec3 color{1.0f};
    float intensity{1.0f};  // W/sr, Radiation intensity of point light source
    float range{0.0f}; // 0 represents infinity
    static constexpr LightType type{LightType::Point};
};

// radiance
struct AreaRectLight {
    // Normal/emission axis is local -Z; +X spans halfWidth, +Y spans halfHeight.
    Transform transform{}; // uses transform.rotation + transform.position
    glm::vec3 color{1.0f};
    float radiance{1.0f}; //  W/(m^2·sr), Radiant brightness of surface light source
    float halfWidth{1.0f};
    float halfHeight{1.0f};
    bool twoSided{false};
    static constexpr LightType type{LightType::AreaRect};
};

}
