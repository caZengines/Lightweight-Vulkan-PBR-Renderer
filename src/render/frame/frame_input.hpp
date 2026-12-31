#pragma once

#include "render/frame/skybox_view.hpp"
#include "render/frame/gpu_light.hpp"
#include <span>
#include <cstdint>
#include <vulkan/vulkan.hpp>
#include <optional>
namespace resource {
class TextureGPU;
} // namespace resource

namespace render {

struct EnvironmentView {
    const resource::TextureGPU* texture = nullptr;
    vk::Sampler sampler{};

    [[nodiscard]] bool valid() const noexcept {
        return texture != nullptr && static_cast<bool>(sampler);
    }
};

struct FrameInput {
    std::span<const GpuLight> lights{}; // Borrowed during beginFrame().
    EnvironmentView environment{};
    std::optional<SkyboxView> skybox{nullptr};   // nullopt = This frame does not draw the sky
    uint32_t        renderFeature{0};
    // Subsequent: UI drawData/camera overlay/any GPU views that require app parsing
};

} // namespace render
