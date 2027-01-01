#include "render/renderer/renderer_pipelines.hpp"

#include "platform/log.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/post_process/post_process_pipeline_spec.hpp"
#include "resource/gpu/shader_library.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>

namespace render {

RendererPipelines::RendererPipelines(RenderContext& context, const resource::ShaderLibrary& shaders,
                                     ShaderPrograms programs, ShaderLayouts layouts)
    : programs_(std::move(programs)), layouts_(context), pipelines_(context.device, shaders) {
    if (!layouts.main || !layouts.tonemap || !programs_.hasTonemap()) {
        throw std::invalid_argument("Material and tonemap programs require resolved layouts");
    }
    const auto layoutFor = [&](const LayoutSet& sets, const std::string& path) {
        std::vector<PushConstantRangeSpec> ranges;
        if (const auto& pc = shaders.pushConstant(path)) {
            ranges.push_back({pc->stageFlags, pc->offset, pc->size});
        }
        return &layouts_.getFor(sets.bySetIndex, ranges);
    };
    graphicsLayout_ = layoutFor(*layouts.main, programs_.material.path);
    tonemapLayout_ = layoutFor(*layouts.tonemap, programs_.tonemap.path);
    if (layouts.skybox) skyboxLayout_ = &layouts_.getFor(layouts.skybox->bySetIndex);

    const auto constants = shaders.specializationConstants(programs_.material.path);
    const auto requireConstant = [&](uint32_t id) {
        if (std::ranges::none_of(constants, [id](const auto& c) { return c.id == id; })) {
            throw std::runtime_error("Missing specialization constant id=" + std::to_string(id) +
                                     " in " + programs_.material.path);
        }
    };
    for (const auto& info : kActiveMaterialUvSlots) requireConstant(static_cast<uint32_t>(info.first));
    requireConstant(static_cast<uint32_t>(MaterialUvSlot::Transform));
    requireConstant(6u);
}

void RendererPipelines::setSceneTarget(const SceneTarget& target) {
    if (colorFormat_ == target.colorFormat &&
        depthFormat_ == target.depthFormat &&
        samples_     == target.samples) {
        return;
    }
    for (auto& row : variants_) row.fill(nullptr);
    skyboxPipeline_ = nullptr;
    colorFormat_ = target.colorFormat;
    depthFormat_ = target.depthFormat;
    samples_     = target.samples;
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] raster variant cache reset: color=" +
            std::to_string(static_cast<int>(target.colorFormat)) +
            " depth=" + std::to_string(static_cast<int>(target.depthFormat)) +
            " samples=" + std::to_string(static_cast<int>(target.samples)));
}

const GraphicsPipeline* RendererPipelines::skybox() {
    if (skyboxPipeline_) return skyboxPipeline_;
    if (!skyboxLayout_ || programs_.skybox.path.empty()) return nullptr;

    GraphicsPipelineSpec spec{};
    spec.colorFormat = colorFormat_;
    spec.depthFormat = depthFormat_;
    spec.msaaSamples = samples_;
    spec.vertexLayout = skyboxVertexLayout();
    spec.topology = vk::PrimitiveTopology::eTriangleList;
    spec.cullMode = vk::CullModeFlagBits::eFront;
    spec.depthTest = true;
    spec.depthWrite = false;
    spec.depthCompareOp = vk::CompareOp::eLessOrEqual;
    spec.blendEnable = false;
    spec.vertEntry = programs_.skybox.vertexEntry;
    spec.fragEntry = programs_.skybox.fragmentEntry;

    skyboxPipeline_ = &pipelines_.get(*skyboxLayout_, programs_.skybox.path, spec);
    return skyboxPipeline_;
}

const GraphicsPipeline* RendererPipelines::raster(MaterialPipelineKey key, bool blend) {
    const uint32_t index = key & (kMaterialPipelineVariantCount - 1u);
    const GraphicsPipeline*& slot = variants_[blend ? 1u : 0u][index];
    if (slot) return slot;

    GraphicsPipelineSpec spec;
    spec.colorFormat = colorFormat_;
    spec.depthFormat = depthFormat_;
    spec.msaaSamples = samples_;
    spec.vertexLayout = meshVertexLayout();
    spec.depthWrite  = !blend;
    spec.blendEnable = blend;
    spec.vertEntry = programs_.material.vertexEntry;
    spec.fragEntry = programs_.material.fragmentEntry;

    spec.SpecializationConstants.reserve(kActiveMaterialUvSlots.size() + 2);
    std::string detail;
    for (const auto& info : kActiveMaterialUvSlots) {
        const uint32_t value = uvSetFromKey(key, info.first);
        spec.SpecializationConstants.emplace_back(
            SpecializationConstantValue{static_cast<uint32_t>(info.first), value});
        if (!detail.empty()) detail += ", ";
        detail += std::to_string(static_cast<uint32_t>(info.first)) + "=" + (value ? "1" : "0");
    }
    const uint32_t hasTransform = (key & kTextureTransformBit) ? 1u : 0u;
    spec.SpecializationConstants.emplace_back(
        SpecializationConstantValue{static_cast<uint32_t>(MaterialUvSlot::Transform), hasTransform});

    const uint32_t hasClearcoat = (key & kClearcoatBit) ? 1u : 0u;
    spec.SpecializationConstants.emplace_back(
        SpecializationConstantValue{6u, hasClearcoat});

    slot = &pipelines_.get(*graphicsLayout_, programs_.material.path, spec);
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] raster pipeline variant created: key=" + std::to_string(key) +
        " (" + detail + ", cc=" + std::to_string(hasClearcoat) + ") " +
        (blend ? " blend" : " opaque"));
    return slot;
}

const GraphicsPipeline* RendererPipelines::tonemap(vk::Format presentFormat) {
    if (tonemapPipeline_ && tonemapPipelineFormat_ == presentFormat) {
        return tonemapPipeline_;
    }

    PostProcessPipelineSpec passSpec{
        .colorFormat = presentFormat,
        .fragmentEntry = programs_.tonemap.fragmentEntry,
    };
    tonemapPipeline_ = &pipelines_.get(
        *tonemapLayout_, programs_.tonemap.path, passSpec.toGraphicsPipelineSpec());
    tonemapPipelineFormat_ = presentFormat;
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] tonemap pipeline created: format=" +
            std::to_string(static_cast<int>(presentFormat)));
    return tonemapPipeline_;
}

}  // namespace render
