#pragma once

#include <vulkan/vulkan.hpp>
namespace resource { 
class TextureGPU; 

} // namespace resource

namespace render {

struct SkyboxView {
    const resource::TextureGPU* environment = nullptr;  // non-owning; scene handle keeps it alive
    vk::Sampler                 sampler{};
    float                       intensity       = 1.0f;
    float                       rotationRadians = 0.0f;

    [[nodiscard]] bool valid() const noexcept { return environment && sampler; }
};

}  // namespace render