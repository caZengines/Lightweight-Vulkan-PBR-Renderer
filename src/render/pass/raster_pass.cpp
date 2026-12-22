#include "render/pass/raster_pass.hpp"

#include "render/gpu/instance_buffer.hpp"
#include "render/material/material.hpp"
#include "render/pipeline/graphics_pipeline.hpp"
#include "resource/asset/resource_registry.hpp"
#include "vulkan/vulkan.hpp"

#include <array>
#include <cassert>

namespace render {


RasterPass::RasterPass(RasterPassInput& input)
    : input_(input) {}

void RasterPass::record(const PassContext& ctx) const {
    assert(ctx.scene.valid());

    vk::ClearValue clearColor = vk::ClearColorValue(0.027f, 0.034f, 0.051f, 1.0f);
    vk::ClearValue clearDepth = vk::ClearDepthStencilValue(1.0f, 0);

    vk::RenderingAttachmentInfo attachmentInfo;
    attachmentInfo.setImageView(ctx.scene.colorView)
                  .setImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                  .setLoadOp(vk::AttachmentLoadOp::eClear)
                  .setClearValue(clearColor);
    if (ctx.scene.samples != vk::SampleCountFlagBits::e1) {
        attachmentInfo.setResolveImageView(ctx.scene.resolveView)
                      .setResolveImageLayout(vk::ImageLayout::eColorAttachmentOptimal)
                      .setResolveMode(vk::ResolveModeFlagBits::eAverage)
                      .setStoreOp(vk::AttachmentStoreOp::eDontCare);
    } else {
        attachmentInfo.setStoreOp(vk::AttachmentStoreOp::eStore);
    }

    vk::RenderingAttachmentInfo depthInfo;
    depthInfo.setImageView(ctx.scene.depthView)
             .setImageLayout(vk::ImageLayout::eDepthAttachmentOptimal)
             .setLoadOp(vk::AttachmentLoadOp::eClear)
             .setStoreOp(vk::AttachmentStoreOp::eDontCare)
             .setClearValue(clearDepth);

    vk::RenderingInfo renderingInfo;
    vk::Rect2D renderArea;
    renderArea.setOffset({0, 0}).setExtent(ctx.scene.extent);
    renderingInfo.setRenderArea(renderArea)
                 .setLayerCount(1)
                 .setColorAttachments(attachmentInfo)
                 .setPDepthAttachment(&depthInfo);

    ctx.cmd.beginRendering(renderingInfo);

    const float width = static_cast<float>(ctx.scene.extent.width);
    const float height = static_cast<float>(ctx.scene.extent.height);
    ctx.cmd.setViewport(0, vk::Viewport(0.0f, 0.0f, width, height, 0.0f, 1.0f));
    ctx.cmd.setScissor(0, vk::Rect2D(vk::Offset2D(0, 0), ctx.scene.extent));

    BindCache binder{};

    auto drawBuckets = [&](std::span<const RasterBucket> buckets) {
        const Material* boundMaterial = nullptr;

        for (const RasterBucket& bucket : buckets) {
            if (!bucket.pipeline) continue;
            if (bucket.items.empty() && bucket.blendItems.empty()) continue;

            binder.bind(ctx, *bucket.pipeline);
            boundMaterial = nullptr; // Reset after switching pipeline/layout

            const vk::ShaderStageFlags pushConstantStages =
                bucket.pipeline->pushConstantStages();

            auto drawItem = [&](const RenderItem& item) {
                if (item.instanceCount == 0) return;
                assert(item.mesh && item.material && item.instances);

                if (item.material != boundMaterial) {
                    ctx.cmd.bindDescriptorSets(
                        vk::PipelineBindPoint::eGraphics,
                        bucket.pipeline->layout(),
                        1,
                        item.material->getDescriptorSet(),
                        nullptr);

                    if (pushConstantStages) {
                        ctx.cmd.pushConstants<render::PushConstantBlock>(
                            bucket.pipeline->layout(),
                            pushConstantStages,
                            0,
                            item.material->getPushConstantBlock());
                    }
                    boundMaterial = item.material;
                }

                const std::array<vk::Buffer, 2> vertexBuffers{
                    item.mesh->vertexBuffer(),
                    item.instances->handle()};
                constexpr std::array<vk::DeviceSize, 2> offsets{0, 0};

                ctx.cmd.bindVertexBuffers(0, vertexBuffers, offsets);
                ctx.cmd.bindIndexBuffer(item.mesh->indexBuffer(), 0, vk::IndexType::eUint32);
                ctx.cmd.drawIndexed(item.mesh->indexCount(),
                                    item.instanceCount,
                                    0, 0,
                                    item.firstInstance);
            };

            for (const RenderItem& item : bucket.items) drawItem(item);
            for (const RenderItem* item : bucket.blendItems) drawItem(*item);
        }
    };

    drawBuckets(input_.opaqueBuckets);

    if (input_.skybox && input_.skybox->pipeline && input_.skybox->mesh) {
        const SkyboxDraw& sky = *input_.skybox;
        binder.bind(ctx, *sky.pipeline);
        
        ctx.cmd.bindVertexBuffers(0, {sky.mesh->vertexBuffer()}, {0});
        ctx.cmd.bindIndexBuffer(sky.mesh->indexBuffer(), 0, vk::IndexType::eUint32);
        ctx.cmd.drawIndexed(sky.mesh->indexCount(), 1, 0, 0, 0);
    }

    drawBuckets(input_.blendBuckets);

    if(input_.particles.pipeline && input_.particles.vertexCount > 0) {
        binder.bind(ctx, *input_.particles.pipeline);
        ctx.cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                   input_.particles.pipeline->layout(),
                                   2,
                                   input_.particles.set,
                                   nullptr);
        ctx.cmd.draw(input_.particles.vertexCount, 1, 0, 0);
    }

    ctx.cmd.endRendering();
}

}  // namespace render
