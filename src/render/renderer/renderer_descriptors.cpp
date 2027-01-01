#include "render/renderer/renderer_descriptors.hpp"

#include "render/descriptor/descriptor_budget.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/frame/frame_resources.hpp"
#include "render/frame/render_target.hpp"
#include "render/material/material_registry.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"

#include <array>
#include <stdexcept>

namespace render {

static rhi::DescriptorPoolBudget poolBudget(ShaderLayouts layouts, size_t materialCount) {
    if (!layouts.main || layouts.main->bySetIndex.size() < 2 ||
        layouts.main->bindingTables.size() < 2) {
        throw std::invalid_argument("Material shader requires sets 0 and 1");
    }
    if (!layouts.tonemap || layouts.tonemap->bySetIndex.size() <= 3 ||
        layouts.tonemap->bindingTables.size() <= 3) {
        throw std::invalid_argument("Tonemap shader requires set 3");
    }
    PoolBudgetBuilder budget;
    budget.add(layouts.main->bindingTables[0], kMaxFramesInFlight);
    budget.add(layouts.main->bindingTables[1], materialCount);
    budget.add(layouts.tonemap->bindingTables[3], kMaxFramesInFlight);
    return budget.build();
}

RendererDescriptors::RendererDescriptors(vk::raii::Device& device, ShaderLayouts layouts,
                                         MaterialRegistry& materials, vk::Sampler hdrSampler)
    : device_(device), layouts_(layouts), hdrSampler_(hdrSampler),
      allocator_(device, poolBudget(layouts, materials.size())) {
    if (!hdrSampler_) throw std::invalid_argument("Tonemap requires an HDR sampler");

    const auto& main = *layouts.main;
    for (const auto& material : materials.materials()) {
        const auto set = allocator_.allocate(main.bySetIndex[1], main.bindingTables[1]);
        const auto values = material->descriptorWrites();
        rhi::DescriptorWriter writer(device, set.set, main.bindingTables[1]);
        writer.writeAll(values);
        writer.flush();
        material->attachSet(set.id, set.set);
    }
    tonemapSets_ = allocator_.allocate(layouts.tonemap->bySetIndex[3],
                                       layouts.tonemap->bindingTables[3], kMaxFramesInFlight);
}

void RendererDescriptors::bindScene(const SceneTarget& scene) {
    const auto view = scene.samples == vk::SampleCountFlagBits::e1 ? scene.colorView : scene.resolveView;
    const std::array images{vk::DescriptorImageInfo{nullptr, view, vk::ImageLayout::eShaderReadOnlyOptimal}};
    const std::array samplers{vk::DescriptorImageInfo{hdrSampler_}};
    const std::array values{
        rhi::imageWrite("sceneHdr", images),
        rhi::imageWrite("sceneHdrSampler", samplers),
    };
    for (const auto& set : tonemapSets_) {
        rhi::DescriptorWriter writer(device_, set.set, layouts_.tonemap->bindingTables[3]);
        writer.writeAll(values);
        writer.flush();
    }
}

}  // namespace render
