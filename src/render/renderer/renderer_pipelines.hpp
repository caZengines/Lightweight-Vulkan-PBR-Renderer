#pragma once

#include "render/frame/render_target.hpp"
#include "render/material/material_pipeline_key.hpp"
#include "render/pipeline/graphics_pipeline_library.hpp"
#include "render/pipeline/pipeline_layout_library.hpp"
#include "render/shader_layouts.hpp"
#include "render/shader_programs.hpp"

#include <array>

namespace render {

// The libraries own all layouts and pipelines. Variant pointers borrow stable cache entries.
class RendererPipelines final {
public:
    RendererPipelines(RenderContext& context, const resource::ShaderLibrary& shaders,
                      ShaderPrograms programs, ShaderLayouts layouts);

    void setSceneTarget(const SceneTarget& target);
    [[nodiscard]] const GraphicsPipeline* skybox();
    [[nodiscard]] const GraphicsPipeline* raster(MaterialPipelineKey key, bool blend);
    [[nodiscard]] const GraphicsPipeline* tonemap(vk::Format presentFormat);

private:
    ShaderPrograms programs_;
    PipelineLayoutLibrary layouts_;
    GraphicsPipelineLibrary pipelines_;
    const PipelineLayout* graphicsLayout_ = nullptr;
    const PipelineLayout* skyboxLayout_ = nullptr;
    const PipelineLayout* tonemapLayout_ = nullptr;

    std::array<std::array<const GraphicsPipeline*, kMaterialPipelineVariantCount>, 2> variants_{};
    vk::Format colorFormat_ = vk::Format::eUndefined;
    vk::Format depthFormat_ = vk::Format::eUndefined;
    vk::SampleCountFlagBits samples_ = vk::SampleCountFlagBits::e1;
    const GraphicsPipeline* skyboxPipeline_ = nullptr;
    const GraphicsPipeline* tonemapPipeline_ = nullptr;
    vk::Format tonemapPipelineFormat_ = vk::Format::eUndefined;
};

}  // namespace render
