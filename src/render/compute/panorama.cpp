#include "render/compute/panorama.hpp"

#include "render/compute/compute_pipeline.hpp"
#include "render/descriptor/descriptor_budget.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/pipeline/pipeline_layout_library.hpp"
#include "resource/gpu/texturegpu.hpp"
#include "rhi/command/command_pool.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <array>
#include <utility>

namespace render {

void convertPanorama(RenderContext& context, const rhi::RhiFactory& factory,
                     rhi::CommandPool& pool, const resource::ShaderLibrary& shaders,
                     const DescriptorSetLayoutLibrary& layouts, std::string_view shaderPath,
                     const resource::TextureGPU& panorama, const rhi::VmaImage& cube,
                     uint32_t faceSize) {
    const auto& sets = layouts.layoutSetFor(std::array{shaderPath});
    const auto& bindings = sets.bindingTables.at(1);
    PipelineLayoutLibrary pipelineLayouts(context);
    const auto& layout = pipelineLayouts.getFor(sets.bySetIndex);
    const auto pipeline = createComputePipeline(context.device, layout, shaders, shaderPath, {});

    // Longitude wraps at the seam. Latitude clamps at the two poles.
    vk::SamplerCreateInfo info{};
    info.setMinFilter(vk::Filter::eLinear).setMagFilter(vk::Filter::eLinear)
        .setAddressModeU(vk::SamplerAddressMode::eRepeat)
        .setAddressModeV(vk::SamplerAddressMode::eClampToEdge);
    const vk::raii::Sampler sampler(context.device, info);
    const auto faces = factory.createImageView(cube, rhi::ImageViewDesc{
        .format = vk::Format::eR16G16B16A16Sfloat,
        .viewType = vk::ImageViewType::e2DArray,
        .layerCount = 6,
    });

    // This set and the storage view only live until the one-shot fence signals.
    PoolBudgetBuilder budget;
    budget.add(bindings, 1);
    rhi::DescriptorSetAllocator allocator(context.device, budget.build());
    const auto set = allocator.allocate(sets.bySetIndex.at(1), bindings);
    const std::array source{vk::DescriptorImageInfo({}, panorama.view(), vk::ImageLayout::eShaderReadOnlyOptimal)};
    const std::array sampling{vk::DescriptorImageInfo(*sampler)};
    const std::array destination{vk::DescriptorImageInfo({}, *faces, vk::ImageLayout::eGeneral)};
    const std::array writes{
        rhi::imageWrite("panorama", source),
        rhi::imageWrite("panoramaSampler", sampling),
        rhi::imageWrite("cubeFaces", destination),
    };
    rhi::DescriptorWriter writer(context.device, set.set, bindings);
    writer.writeAll(writes);
    writer.flush();

    auto cmd = pool.beginSingleTimeCommands();
    factory.imageBarrier(cmd, cube.getHandle(), vk::ImageLayout::eUndefined,
                         vk::ImageLayout::eGeneral, {}, vk::AccessFlagBits2::eShaderStorageWrite,
                         {}, vk::PipelineStageFlagBits2::eComputeShader,
                         vk::ImageAspectFlagBits::eColor, 6);
    cmd.bindPipeline(pipeline.bindPoint(), pipeline.binding());
    cmd.bindDescriptorSets(pipeline.bindPoint(), pipeline.layout(), 1, set.set, nullptr);
    constexpr uint32_t groupSize = 8;  // Matches csMain's X and Y dimensions.
    const auto groups = (faceSize + groupSize - 1) / groupSize;
    cmd.dispatch(groups, groups, 6);
    factory.imageBarrier(cmd, cube.getHandle(), vk::ImageLayout::eGeneral,
                         vk::ImageLayout::eShaderReadOnlyOptimal,
                         vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderSampledRead,
                         vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eFragmentShader,
                         vk::ImageAspectFlagBits::eColor, 6);
    pool.endSingleTimeCommands(std::move(cmd));
}

}  // namespace render
