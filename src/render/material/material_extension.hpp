#pragma once

#include "resource/asset/asset_handle.hpp"
#include "resource/gpu/sampler.hpp"
#include "rhi/descriptor/descriptor_write.hpp"
#include "rhi/memory/vma_allocator.hpp"

#include <array>
#include <vector>

#include <vulkan/vulkan.hpp>

namespace resource {

struct ClearcoatData;
class ResourceRegistry;

} // namespace resource

namespace render {

// GPU-side state for KHR_materials_clearcoat. One instance exists per Material
// and always fills the clearcoat bindings of set 1; a material without the
// extension uses the default textures and identity UV transforms.
class Clearcoat {
public:
    Clearcoat(const resource::ClearcoatData* data,
              std::array<resource::AssetHandle, 3> handles,
              const Sampler& texSampler,
              const Sampler& norSampler,
              const resource::ResourceRegistry& registry,
              VmaAllocator alloc);

    Clearcoat(const Clearcoat&) = delete;
    Clearcoat& operator=(const Clearcoat&) = delete;
    Clearcoat(Clearcoat&&) = default;
    Clearcoat& operator=(Clearcoat&&) = default;

    // Writes for set 1 bindings 3 (maps), 4 (samplers), and 5 (transforms).
    [[nodiscard]] std::vector<rhi::DescriptorWrite> descriptorWrites() const;

private:
    std::array<resource::AssetHandle, 3>        handles_{};
    std::array<vk::DescriptorImageInfo, 3>      mapInfos_{};
    std::array<vk::DescriptorImageInfo, 3>      samplerInfos_{};
    rhi::VmaBuffer                              transforms_{};
    vk::DescriptorBufferInfo                    transformsInfo_{};
};

} // namespace render