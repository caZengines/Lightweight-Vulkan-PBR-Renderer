#pragma once

#include "render/frame/frame_input.hpp"
#include "render/pass/raster_pass.hpp"

#include <vector>

namespace render {

class RendererPipelines;

// Scratch storage for one frame. Returned spans borrow this queue and the scene's item list.
class RasterQueue final {
public:
    [[nodiscard]] RasterPassInput prepare(std::span<const RenderItem> items,
                                          const FrameInput& input, RendererPipelines& pipelines);

private:
    std::vector<RasterBucket> opaque_;
    std::vector<RasterBucket> blend_;
    std::vector<const RenderItem*> sorted_;
};

}  // namespace render
