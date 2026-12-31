#pragma once

#include <vulkan/vulkan.hpp>
#include <glm/glm.hpp>
namespace render {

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

// Unique runtime config. The instance is owed by app::Runtime
struct RuntimeSettings {
    DisplaySettings  display{};
    SkyboxSettings   skybox{};
    uint32_t         renderFeature{0};
    float            exposure = 1.0f;      // Reserved for tone mapping
};

} // namespace render
