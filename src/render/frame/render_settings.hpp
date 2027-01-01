#pragma once

#include <vulkan/vulkan.hpp>
#include <cstdint>
namespace render {

// Bit positions match common.slang. Keep the startup appearance of the scene.
enum class RenderFeature : uint32_t {
    clearcoat = 1u << 0,
    baseColor = 1u << 1,
    normal = 1u << 2,
    metallicRoughness = 1u << 3,
    occlusion = 1u << 4,
    emission = 1u << 5,
    ibl = 1u << 6,
    directLight = 1u << 7,
};

constexpr uint32_t bit(RenderFeature feature) noexcept {
    return static_cast<uint32_t>(feature);
}

enum class DebugView : uint32_t {
    shaded, baseColor, worldNormal, metallic, roughness, occlusion, emission
};

struct DisplaySettings {
    vk::SampleCountFlagBits msaaSamples          = vk::SampleCountFlagBits::e4;
    vk::PresentModeKHR      preferredPresentMode = vk::PresentModeKHR::eFifo;
    double                  targetFPS            = 0.0; 
};

struct SkyboxSettings {
    bool  visible         = true;
    float intensity       = 1.0f;
    float rotationRadians = 0.0f;
};

// Owned by app::Runtime.
struct RuntimeSettings {
    DisplaySettings  display{};
    SkyboxSettings   skybox{};
    uint32_t         renderFeature = bit(RenderFeature::baseColor) | bit(RenderFeature::normal)
        | bit(RenderFeature::metallicRoughness) | bit(RenderFeature::occlusion)
        | bit(RenderFeature::emission) | bit(RenderFeature::ibl) | bit(RenderFeature::directLight);
    DebugView        debugView = DebugView::shaded;
    float            exposure = 1.0f;
};

} // namespace render
