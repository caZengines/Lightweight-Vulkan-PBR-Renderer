#pragma once
#include "scene/light_type.hpp"
#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace scene {

struct Light {
    uint32_t    lightId{0}; // 0 represents invalid
    std::string name{};
    bool        enabled{true};
    std::variant<DirectionLight, PointLight, AreaRectLight> lightInfo;
};

[[nodiscard]] inline LightType lightTypeOf(const Light& l) noexcept {
    return std::visit([](const auto& info) noexcept -> LightType { return info.type; },
                      l.lightInfo);
}

// Creates an unregistered light with its type-specific defaults. An empty
// name selects a readable default for the chosen type; lightId stays 0 until
// Scene::addLight() assigns it.
[[nodiscard]] inline Light makeLight(LightType type, std::string name = {}) {
    Light light{};
    const char* defaultName = "";
    switch (type) {
        case LightType::Directional:
            light.lightInfo = DirectionLight{};
            defaultName = "Directional Light";
            break;
        case LightType::Point:
            light.lightInfo = PointLight{};
            defaultName = "Point Light";
            break;
        case LightType::AreaRect:
            light.lightInfo = AreaRectLight{};
            defaultName = "Area Rect Light";
            break;
    }
    light.name = name.empty() ? std::string(defaultName) : std::move(name);
    return light;
}

// Switches the active light variant while preserving lightId, name, enabled,
// transform, and color. Energy, shape, and sidedness take the target type's
// defaults so switching types does not reinterpret old units.
inline void setLightType(Light& light, LightType type) {
    if (lightTypeOf(light) == type) return;

    const Transform transform = std::visit(
        [](const auto& info) { return info.transform; }, light.lightInfo);
    const glm::vec3 color = std::visit(
        [](const auto& info) { return info.color; }, light.lightInfo);

    auto applyCommon = [&](auto& info) {
        info.transform = transform;
        info.color = color;
    };
    switch (type) {
        case LightType::Directional: {
            DirectionLight info{};
            applyCommon(info);
            light.lightInfo = info;
            break;
        }
        case LightType::Point: {
            PointLight info{};
            applyCommon(info);
            light.lightInfo = info;
            break;
        }
        case LightType::AreaRect: {
            AreaRectLight info{};
            applyCommon(info);
            light.lightInfo = info;
            break;
        }
    }
}


template<class Visitor>
decltype(auto) visitLight(Light& l, Visitor&& v) {
    return std::visit(std::forward<Visitor>(v), l.lightInfo);
}
template<class Visitor>
decltype(auto) visitLight(const Light& l, Visitor&& v) {
    return std::visit(std::forward<Visitor>(v), l.lightInfo);
}

} // namespace scene
