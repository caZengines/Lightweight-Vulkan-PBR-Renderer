#include "render/pass/command_recorder.hpp"

#include "rhi/device/rhi_factory.hpp"
#include <vulkan/vulkan_raii.hpp>

#include <cassert>

namespace render {

CommandRecorder::CommandRecorder(const rhi::RhiFactory& factory) noexcept
    : factory_(factory) {}

void CommandRecorder::begin(vk::raii::CommandBuffer& cmd,
                            const SceneTarget& scene,
                            const PresentTarget& present) {
    assert(scene.valid());
    assert(present.valid());
    cmd.begin({});

    factory_.imageBarrier(cmd, present.image,
                          vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          {},
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::ImageAspectFlagBits::eColor);

    // Shared attachments outlive the frame slot. Discarding their contents
    // still requires ordering the layout transition after prior stores.
    // Tonemapping reads the single-sample image before its next reuse.
    const vk::PipelineStageFlags2 colorOutput = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
    const auto sampledStages = colorOutput | vk::PipelineStageFlagBits2::eFragmentShader;
    const bool multisampled = scene.samples != vk::SampleCountFlagBits::e1;
    factory_.imageBarrier(cmd, scene.colorImage,
                          vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          multisampled ? colorOutput : sampledStages,
                          colorOutput,
                          vk::ImageAspectFlagBits::eColor);
    if (multisampled) {
        factory_.imageBarrier(cmd, scene.resolveImage,
                              vk::ImageLayout::eUndefined,
                              vk::ImageLayout::eColorAttachmentOptimal,
                              vk::AccessFlagBits2::eColorAttachmentWrite,
                              vk::AccessFlagBits2::eColorAttachmentWrite,
                              sampledStages, colorOutput,
                              vk::ImageAspectFlagBits::eColor);
    }

    factory_.imageBarrier(cmd, scene.depthImage,
                          vk::ImageLayout::eUndefined,
                          vk::ImageLayout::eDepthAttachmentOptimal,
                          vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                          vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                          vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                              vk::PipelineStageFlagBits2::eLateFragmentTests,
                          vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                              vk::PipelineStageFlagBits2::eLateFragmentTests,
                          vk::ImageAspectFlagBits::eDepth);
}

void CommandRecorder::prepareSceneForSampling(vk::raii::CommandBuffer& cmd, const SceneTarget& scene) {
    const vk::Image sampledImage = (scene.samples != vk::SampleCountFlagBits::e1)
                                    ? scene.resolveImage
                                    : scene.colorImage;
    factory_.imageBarrier(cmd, sampledImage,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          vk::ImageLayout::eShaderReadOnlyOptimal,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          vk::AccessFlagBits2::eShaderRead,
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::PipelineStageFlagBits2::eFragmentShader,
                          vk::ImageAspectFlagBits::eColor);
}

void CommandRecorder::end(vk::raii::CommandBuffer& cmd, const PresentTarget& present) {
    assert(present.valid());

    factory_.imageBarrier(cmd, present.image,
                          vk::ImageLayout::eColorAttachmentOptimal,
                          vk::ImageLayout::ePresentSrcKHR,
                          vk::AccessFlagBits2::eColorAttachmentWrite,
                          {},
                          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                          vk::PipelineStageFlagBits2::eBottomOfPipe,
                          vk::ImageAspectFlagBits::eColor);

    cmd.end();
}

}  // namespace render
