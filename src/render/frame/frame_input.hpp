#pragma once

#include "render/frame/skybox_view.hpp"
#include "render/frame/render_settings.hpp"
#include "render/frame/gpu_light.hpp"
#include <glm/glm.hpp>
#include <span>
#include <cstdint>
#include <vulkan/vulkan.hpp>
#include <optional>

namespace render {

// Borrowed views and sampler must outlive every frame using this environment.
struct EnvironmentView {
    vk::ImageView texture{};
    vk::Sampler sampler{};
    vk::ImageView irradiance{};
    vk::ImageView prefiltered{};
    vk::ImageView brdfLut{};

    [[nodiscard]] bool valid() const noexcept {
        return texture && sampler && irradiance && prefiltered && brdfLut;
    }
    bool operator==(const EnvironmentView&) const = default;
};

// Snapshot of one camera before the Vulkan clip-space Y adjustment.
struct CameraView {
    glm::mat4 view{1.0f};
    glm::mat4 projection{1.0f};
    glm::vec3 position{};
};

struct FrameInput {
    CameraView camera{};
    float exposure = 1.0f;
    std::span<const GpuLight> lights{}; // Borrowed during renderFrame().
    EnvironmentView environment{};
    std::optional<SkyboxView> skybox{};
    uint32_t        renderFeature{0};
    DebugView       debugView = DebugView::shaded;
    float           environmentIntensity = 1.0f;
    float           environmentRotation = 0.0f;
};

} // namespace render
