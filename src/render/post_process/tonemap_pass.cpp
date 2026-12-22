#include "render/post_process/tonemap_pass.hpp"
#include "render/pipeline/graphics_pipeline.hpp"

#include <cassert>

namespace render {

TonemapPass::TonemapPass(TonemapPassInput& input)
    : input_(input) {}

void TonemapPass::record(const PassContext& ctx) const {
    assert(ctx.present.valid());
    assert(input_.pipeline && input_.hdrSet);
    assert(ctx.present.extent.width > 0 && ctx.present.extent.height > 0);

    vk::ClearValue clearColor = vk::ClearColorValue(0.0f, 0.0f, 0.0f, 1.0f);
    vk::RenderingAttachmentInfo attachmentInfo;
    attachmentInfo.setImageView(ctx.present.view)
                  .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                  .setLoadOp(vk::AttachmentLoadOp::eClear)
                  .setStoreOp(vk::AttachmentStoreOp::eStore)
                  .setClearValue(clearColor);

    vk::RenderingInfo renderingInfo;
    renderingInfo.setRenderArea(vk::Rect2D(vk::Offset2D(0, 0), ctx.present.extent))
                 .setLayerCount(1)
                 .setColorAttachments(attachmentInfo);

    ctx.cmd.beginRendering(renderingInfo);

    const float width = static_cast<float>(ctx.present.extent.width);
    const float height = static_cast<float>(ctx.present.extent.height);
    ctx.cmd.setViewport(0, vk::Viewport(0.0f, 0.0f, width, height, 0.0f, 1.0f));
    ctx.cmd.setScissor(0, vk::Rect2D(vk::Offset2D(0, 0), ctx.present.extent));

    const GraphicsPipeline& pipeline = *input_.pipeline;
    ctx.cmd.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline.binding());
    ctx.cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                               pipeline.layout(),
                               3,
                               input_.hdrSet,
                               nullptr);

    const vk::ShaderStageFlags stages = pipeline.pushConstantStages();
    if (stages) {
        ctx.cmd.pushConstants<float>(pipeline.layout(), stages, 0, input_.exposure);
    }

    ctx.cmd.draw(3, 1, 0, 0);
    ctx.cmd.endRendering();
}
} // namespace render
