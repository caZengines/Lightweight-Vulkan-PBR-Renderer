#pragma once

#include "resource/gpu/texturegpu.hpp"

#include <memory>
#include <string_view>

struct RenderContext;
namespace resource {
class ResourceRegistry;
class ShaderLibrary;
}
namespace render {

class DescriptorSetLayoutLibrary;

// Immutable after baking. The owner must outlive all frames sampling these views.
struct IblMaps {
    std::unique_ptr<resource::TextureGPU> irradiance;
    std::unique_ptr<resource::TextureGPU> prefiltered;
    std::unique_ptr<resource::TextureGPU> brdfLut;
};

// Synchronous one-shot bake. Only the three sampling textures survive the fence.
[[nodiscard]] IblMaps bakeIbl(RenderContext& context, const rhi::RhiFactory& factory,
                              resource::ResourceRegistry& registry,
                              const resource::ShaderLibrary& shaders,
                              const DescriptorSetLayoutLibrary& layouts, std::string_view shaderPath,
                              const resource::TextureGPU& environment, vk::Sampler sampler);

}  // namespace render
