#pragma once

#include <cstdint>
#include <string_view>

struct RenderContext;
namespace resource {
class ShaderLibrary;
class TextureGPU;
}
namespace rhi {
class CommandPool;
class RhiFactory;
class VmaImage;
}

namespace render {
class DescriptorSetLayoutLibrary;

// Synchronous, one-shot conversion on the graphics+compute upload queue.
// The caller owns the panorama and the six-layer RGBA16F destination.
// Writes mip zero in General for the following blit chain.
void convertPanorama(RenderContext& context, const rhi::RhiFactory& factory,
                     rhi::CommandPool& pool, const resource::ShaderLibrary& shaders,
                     const DescriptorSetLayoutLibrary& layouts, std::string_view shaderPath,
                     const resource::TextureGPU& panorama, const rhi::VmaImage& cube,
                     uint32_t faceSize);

}  // namespace render
