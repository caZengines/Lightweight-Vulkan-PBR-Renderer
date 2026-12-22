#pragma once

#include <cstdint>
#include <optional>
#include <span>

#include "render/frame/render_item.hpp"
#include "render/pass/pass.hpp"
#include <vulkan/vulkan_handles.hpp>

namespace render {

class GraphicsPipeline;

// One raster pipeline and the items drawn with it.
struct RasterBucket {
    const GraphicsPipeline*     pipeline = nullptr;

    // Opaque items. directly referencing consecutive segments in items
    std::span<const RenderItem> items;
    // Blend items. pointer array, the sorted order is determined by it
    std::span<const RenderItem* const> blendItems;
};

struct ParticleDraw {
    const GraphicsPipeline* pipeline = nullptr;
    vk::DescriptorSet       set      = nullptr;
    uint32_t                vertexCount = 0;
};

struct SkyboxDraw {
    const GraphicsPipeline* pipeline = nullptr;
    const resource::MeshGPU* mesh = nullptr; 
};

struct RasterPassInput {
    std::optional<SkyboxDraw> skybox;
    std::span<const RasterBucket> opaqueBuckets;
    std::span<const RasterBucket> blendBuckets;
    ParticleDraw particles;
};

// Dynamic-rendering graphics pass.
// Depends on render::GraphicsPipeline, render::Material, render::SceneTarget
// and render::PresentTarget.
class RasterPass final : public Pass {
public:
    explicit RasterPass(RasterPassInput& input);

    void record(const PassContext& ctx) const override;

private:
    RasterPassInput& input_;                
};

}  // namespace render
