#include "render/compute/ibl.hpp"

#include "render/compute/compute_pipeline.hpp"
#include "render/descriptor/descriptor_budget.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/pipeline/pipeline_layout_library.hpp"
#include "resource/asset/resource_registry.hpp"
#include "resource/gpu/shader_library.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"
#include "rhi/device/rhi_factory.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>
#include <vector>

namespace render {

IblMaps bakeIbl(RenderContext& context, const rhi::RhiFactory& factory,
                resource::ResourceRegistry& registry, const resource::ShaderLibrary& shaders,
                const DescriptorSetLayoutLibrary& layouts, std::string_view shaderPath,
                const resource::TextureGPU& environment, vk::Sampler sampler) {
    constexpr auto format = vk::Format::eR16G16B16A16Sfloat;
    constexpr auto required = vk::FormatFeatureFlagBits::eSampledImage |
                              vk::FormatFeatureFlagBits::eSampledImageFilterLinear |
                              vk::FormatFeatureFlagBits::eStorageImage;
    if ((factory.formatProperties(format).optimalTilingFeatures & required) != required) {
        throw std::runtime_error("IBL requires RGBA16F storage and linear filtering");
    }
    auto makeTarget = [&](uint32_t side, uint32_t levels, bool cube) {
        resource::TextureDesc desc{};
        desc.extent = vk::Extent3D(side, side, 1);
        desc.format = format;
        desc.mipLevels = levels;
        desc.generateMips = false;
        desc.usages = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eStorage;
        if (cube) {
            desc.arrayLayers = 6;
            desc.flags = vk::ImageCreateFlagBits::eCubeCompatible;
        }
        return registry.createStorageTexture(desc);
    };

    IblMaps maps{
        .irradiance = makeTarget(32, 1, true),
        .prefiltered = makeTarget(512, 7, true),
        .brdfLut = makeTarget(256, 1, false),
    };
    const auto& sets = layouts.layoutSetFor(std::array{shaderPath});
    const auto& bindings = sets.bindingTables.at(1);
    const auto& pc = shaders.pushConstant(shaderPath).value();
    const std::array ranges{PushConstantRangeSpec{pc.stageFlags, pc.offset, pc.size}};
    PipelineLayoutLibrary pipelineLayouts(context);
    const auto& layout = pipelineLayouts.getFor(sets.bySetIndex, ranges);
    auto pipeline = [&](const char* entry) {
        return createComputePipeline(context.device, layout, shaders, shaderPath, {.entryPoint = entry});
    };
    const auto irradiance = pipeline("irradianceMain");
    const auto prefilter = pipeline("prefilterMain");
    const auto brdf = pipeline("brdfMain");

    // Each recorded dispatch needs its own immutable storage binding until completion.
    const uint32_t dispatchCount = maps.prefiltered->mipLevels() + 2;
    std::vector<vk::raii::ImageView> views;
    views.reserve(dispatchCount);
    PoolBudgetBuilder budget;
    budget.add(bindings, dispatchCount);
    rhi::DescriptorSetAllocator allocator(context.device, budget.build());
    const std::array source{vk::DescriptorImageInfo({}, environment.view(), vk::ImageLayout::eShaderReadOnlyOptimal)};
    const std::array sampling{vk::DescriptorImageInfo(sampler)};
    auto& pool = registry.uploadQueue().pool();
    auto cmd = pool.beginSingleTimeCommands();

    auto bake = [&](const resource::TextureGPU& output, const ComputePipeline& compute) {
        const auto& desc = output.desc();
        const auto& image = output.image();
        factory.imageBarrier(cmd, image.getHandle(), vk::ImageLayout::eUndefined,
                             vk::ImageLayout::eGeneral, {}, vk::AccessFlagBits2::eShaderStorageWrite,
                             {}, vk::PipelineStageFlagBits2::eComputeShader,
                             vk::ImageAspectFlagBits::eColor, desc.arrayLayers, 0, desc.mipLevels);
        cmd.bindPipeline(compute.bindPoint(), compute.binding());
        for (uint32_t mip = 0; mip < desc.mipLevels; ++mip) {
            views.emplace_back(factory.createImageView(image, rhi::ImageViewDesc{
                .format = format, .viewType = vk::ImageViewType::e2DArray,
                .baseMipLevel = mip, .layerCount = desc.arrayLayers,
            }));
            const std::array target{vk::DescriptorImageInfo({}, *views.back(), vk::ImageLayout::eGeneral)};
            const std::array writes{
                rhi::imageWrite("sourceCube", source),
                rhi::imageWrite("sourceSampler", sampling),
                rhi::imageWrite("target", target),
            };
            const auto set = allocator.allocate(sets.bySetIndex.at(1), bindings);
            rhi::DescriptorWriter writer(context.device, set.set, bindings);
            writer.writeAll(writes);
            writer.flush();
            cmd.bindDescriptorSets(compute.bindPoint(), compute.layout(), 1, set.set, nullptr);
            if (desc.mipLevels > 1) {
                const float roughness = static_cast<float>(mip) / (desc.mipLevels - 1);
                cmd.pushConstants<float>(compute.layout(), pc.stageFlags, pc.offset, roughness);
            }
            const uint32_t side = std::max(1u, desc.extent.width >> mip);
            const uint32_t groups = (side + 7) / 8;
            cmd.dispatch(groups, groups, desc.arrayLayers);
        }
        factory.imageBarrier(cmd, image.getHandle(), vk::ImageLayout::eGeneral,
                             vk::ImageLayout::eShaderReadOnlyOptimal,
                             vk::AccessFlagBits2::eShaderStorageWrite, vk::AccessFlagBits2::eShaderSampledRead,
                             vk::PipelineStageFlagBits2::eComputeShader, vk::PipelineStageFlagBits2::eFragmentShader,
                             vk::ImageAspectFlagBits::eColor, desc.arrayLayers, 0, desc.mipLevels);
    };
    bake(*maps.irradiance, irradiance);
    bake(*maps.prefiltered, prefilter);
    bake(*maps.brdfLut, brdf);
    pool.endSingleTimeCommands(std::move(cmd));
    return maps;
}

}  // namespace render
