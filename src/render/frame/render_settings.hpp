#pragma once

#include <vulkan/vulkan.hpp>
#include <glm/glm.hpp>
namespace render {

struct DisplaySettings {
    vk::SampleCountFlagBits msaaSamples          = vk::SampleCountFlagBits::e4;
    vk::PresentModeKHR      preferredPresentMode = vk::PresentModeKHR::eMailbox;
    double                  targetFPS            = 0.0; 
};

struct SkyboxSettings {
    bool  visible         = true;
    float intensity       = 1.0f;
    float rotationRadians = 0.0f;
};

struct LightingSettings {          
    alignas(16) glm::vec4 pos     = {0.0f, 12.0f, 0.0f, 1.0f};
    alignas(16) glm::vec4 color   = glm::vec4(.9f);
    alignas(16) float     intensity = 200.0f;
};

// Unique runtime config. The instance is owed by app::Runtime
struct RuntimeSettings {
    DisplaySettings  display{};
    SkyboxSettings   skybox{};
    LightingSettings lighting{};
    float            exposure = 1.0f;      // Reserved for tone mapping
};

} // namespace render
