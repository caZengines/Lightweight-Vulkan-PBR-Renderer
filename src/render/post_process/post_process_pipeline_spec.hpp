#pragma once

#include "render/pipeline/graphics_pipeline_spec.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace render {

// Vertex entry compiled into every post-process module by including the shared
// fullscreen-triangle shader source.
inline constexpr std::string_view kPostProcessVertexEntry = "postProcessVertMain";

// Pass-specific inputs for a fullscreen post-process pipeline. All
// post-process passes share the same no-depth, no-culling, no-blending,
// single-sample fullscreen-triangle pipeline configuration; only the output
// format, fragment entry point, and specialization constants vary.
struct PostProcessPipelineSpec {
    vk::Format colorFormat = vk::Format::eUndefined;
    bool blendEnable = false;
    std::string fragmentEntry;
    std::vector<SpecializationConstantValue> specializationConstants;

    [[nodiscard]] GraphicsPipelineSpec toGraphicsPipelineSpec() const {
        GraphicsPipelineSpec spec{};
        spec.colorFormat = colorFormat;
        spec.depthFormat = vk::Format::eUndefined;
        spec.msaaSamples = vk::SampleCountFlagBits::e1;
        spec.topology = vk::PrimitiveTopology::eTriangleList;
        spec.cullMode = vk::CullModeFlagBits::eNone;
        spec.frontFace = vk::FrontFace::eCounterClockwise;
        spec.depthCompareOp = vk::CompareOp::eAlways;
        spec.depthTest = false;
        spec.depthWrite = false;
        spec.blendEnable = blendEnable;
        spec.vertexLayout = {};
        spec.vertEntry = std::string(kPostProcessVertexEntry);
        spec.fragEntry = fragmentEntry;
        spec.SpecializationConstants = specializationConstants;
        return spec;
    }
};

}  // namespace render
