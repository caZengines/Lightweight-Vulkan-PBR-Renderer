#pragma once

#include "render/shader_layouts.hpp"
#include "rhi/descriptor/descriptor_set_allocator.hpp"

namespace render {

class MaterialRegistry;
struct SceneTarget;

// App owns this pool before its material registry and renderer. Layouts and sampler are borrowed.
// The allocator owns all sets. Materials and passes only receive non-owning handles.
class RendererDescriptors final {
public:
    RendererDescriptors(vk::raii::Device& device, ShaderLayouts layouts,
                        MaterialRegistry& materials, vk::Sampler hdrSampler);

    [[nodiscard]] ShaderLayouts layouts() const noexcept { return layouts_; }
    [[nodiscard]] rhi::DescriptorSetAllocator& allocator() noexcept { return allocator_; }
    [[nodiscard]] vk::DescriptorSet tonemapSet(uint32_t slot) const { return tonemapSets_.at(slot).set; }

    // All slots must be idle while replacing the shared scene attachment.
    void bindScene(const SceneTarget& scene);

private:
    vk::raii::Device& device_;
    ShaderLayouts layouts_;
    vk::Sampler hdrSampler_;
    rhi::DescriptorSetAllocator allocator_;
    std::vector<rhi::DescriptorSetAllocator::AllocatedSet> tonemapSets_;
};

}  // namespace render
