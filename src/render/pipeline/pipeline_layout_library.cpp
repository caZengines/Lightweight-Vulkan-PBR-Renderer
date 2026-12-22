#include "render/pipeline/pipeline_layout_library.hpp"

#include <algorithm>
#include <tuple>
#include <utility>

namespace render {

PipelineLayout::PipelineLayout(RenderContext& rct, PipelineLayoutSpec layoutSpec) : spec_(std::move(layoutSpec))
{
    // The create info references these arrays during creation.
    std::vector<vk::PushConstantRange> ranges;
    ranges.reserve(spec_.pushConstants.size());
    for(const auto& pc : spec_.pushConstants) {
        ranges.emplace_back(vk::PushConstantRange()
                            .setSize(pc.size)
                            .setOffset(pc.offset)
                            .setStageFlags(pc.stages)
        );
    }

    vk::PipelineLayoutCreateInfo layoutInfo{};
    if(!ranges.empty()) {
        layoutInfo.setPushConstantRanges(ranges);
    }
    layoutInfo.setSetLayouts(spec_.setLayouts);
    layout_ = vk::raii::PipelineLayout(rct.device, layoutInfo);
}

vk::ShaderStageFlags PipelineLayout::pushConstantStages() const noexcept {
    vk::ShaderStageFlags stages{};
    for (const auto& pc : spec_.pushConstants) stages |= pc.stages;
    return stages;
}

PipelineLayoutLibrary::PipelineLayoutLibrary(RenderContext& rct) : rct_(rct) {}

namespace {
void normalizePushConstants(std::vector<PushConstantRangeSpec>& pcs) {
    std::ranges::sort(pcs, [](const PushConstantRangeSpec& a,
                              const PushConstantRangeSpec& b) {
        return std::tuple{a.offset, a.size, static_cast<uint32_t>(a.stages)} <
               std::tuple{b.offset, b.size, static_cast<uint32_t>(b.stages)};
    });
}
} // namespace

const PipelineLayout& PipelineLayoutLibrary::getFor(
            std::span<const vk::DescriptorSetLayout> setLayouts,
            std::span<const PushConstantRangeSpec> pcs) {
    PipelineLayoutSpec spec{};
    spec.setLayouts.assign(setLayouts.begin(), setLayouts.end());
    spec.pushConstants.assign(pcs.begin(), pcs.end());
    normalizePushConstants(spec.pushConstants);

    if (const auto it = cache_.find(spec); it != cache_.end()) {
        return *it->second;
    }

    // make_unique cannot access the private constructor even from this friend.
    auto layout = std::unique_ptr<PipelineLayout>(new PipelineLayout(rct_, spec));
    auto [it, inserted] = cache_.emplace(std::move(spec), std::move(layout));
    (void)inserted;
    return *it->second;
}

const PipelineLayout* PipelineLayoutLibrary::findRaw(const PipelineLayoutSpec& spec) const {
    for (const auto& [k, v] : cache_) {
        const auto& s = v->spec();
        if (s.setLayouts    == spec.setLayouts &&
            s.pushConstants == spec.pushConstants) {
            return v.get();
        }
    }
    return nullptr;
}

} // namespace render
