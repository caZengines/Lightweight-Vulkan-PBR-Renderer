#include "render/renderer/raster_queue.hpp"

#include "render/material/material.hpp"
#include "render/renderer/renderer_pipelines.hpp"

#include <algorithm>

namespace render {

RasterPassInput RasterQueue::prepare(std::span<const RenderItem> items,
                                     const FrameInput& input, RendererPipelines& pipelines) {
    opaque_.clear();
    blend_.clear();
    sorted_.clear();

    // Scene emits batched opaque items followed by one item per transparent instance.
    const auto firstBlend = std::ranges::find_if(items, [](const RenderItem& item) {
        return item.material->isBlend();
    });
    const auto opaqueCount = static_cast<size_t>(firstBlend - items.begin());
    for (const auto& item : items.subspan(opaqueCount)) sorted_.push_back(&item);

    const auto depth = [&](const RenderItem* item) {
        return -(input.camera.view * glm::vec4(item->worldCenter, 1.0f)).z;
    };
    std::ranges::sort(sorted_, [&](const RenderItem* a, const RenderItem* b) {
        const float da = depth(a), db = depth(b);
        if (da != db) return da > db;
        if (a->material->id() != b->material->id()) return a->material->id() < b->material->id();
        return a->firstInstance < b->firstInstance;
    });

    // Only contiguous runs may share a bucket without changing the draw order.
    const auto group = [&](size_t count, auto itemAt, auto emit) {
        for (size_t begin = 0; begin < count;) {
            const auto key = itemAt(begin)->material->pipelineKey();
            size_t end = begin + 1;
            while (end < count && itemAt(end)->material->pipelineKey() == key) ++end;
            emit(key, begin, end - begin);
            begin = end;
        }
    };
    group(opaqueCount, [&](size_t i) { return &items[i]; },
          [&](MaterialPipelineKey key, size_t begin, size_t count) {
              opaque_.push_back({pipelines.raster(key, false), items.subspan(begin, count), {}});
          });
    group(sorted_.size(), [&](size_t i) { return sorted_[i]; },
          [&](MaterialPipelineKey key, size_t begin, size_t count) {
              blend_.push_back({pipelines.raster(key, true), {}, std::span{sorted_}.subspan(begin, count)});
          });

    RasterPassInput result{.opaqueBuckets = opaque_, .blendBuckets = blend_};
    if (input.skybox && input.skybox->valid()) {
        if (const auto* pipeline = pipelines.skybox()) {
            result.skybox = SkyboxDraw{pipeline, input.skybox->cubeMesh};
        }
    }
    return result;
}

}  // namespace render
