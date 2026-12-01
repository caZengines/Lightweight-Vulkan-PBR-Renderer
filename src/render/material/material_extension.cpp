#include "render/material/material_extension.hpp"

#include "resource/asset/resource_registry.hpp"
#include "resource/import/gltf_importer.hpp"

#include <array>
#include <cstring>
#include <span>
#include <utility>

#include <glm/glm.hpp>

namespace render {

Clearcoat::Clearcoat(const resource::ClearcoatData* data,
                     std::array<resource::AssetHandle, 3> handles,
                     const Sampler& texSampler,
                     const Sampler& norSampler,
                     const resource::ResourceRegistry& registry,
                     VmaAllocator alloc)
    : handles_(std::move(handles))
{
    for (size_t i = 0; i < handles_.size(); ++i) {
        const auto slot = static_cast<resource::ClearcoatTextureSlot>(i);

        // Missing textures use the registry's Null Object defaults: white for
        // factors/roughness and a flat normal for the normal texture.
        const resource::TextureGPU& texture =
            handles_[i].valid()
                ? registry.texture(handles_[i])
                : (slot == resource::ClearcoatTextureSlot::Normal
                       ? registry.defaultNormal()
                       : registry.defaultAlbedo());

        mapInfos_[i].setImageView(texture.view())
                    .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
        samplerInfos_[i].setSampler(
            slot == resource::ClearcoatTextureSlot::Normal
                ? norSampler.getSampler()
                : texSampler.getSampler());
    }

    std::array<glm::vec4, 6> rows{};
    for (size_t i = 0; i < 3; ++i) {
        const glm::mat3 transform =
            data ? data->slots[i].transform : glm::mat3(1.0f);
        rows[i * 2 + 0] =
            glm::vec4(transform[0][0], transform[1][0], transform[2][0], 0.0f);
        rows[i * 2 + 1] =
            glm::vec4(transform[0][1], transform[1][1], transform[2][1], 0.0f);
    }

    vk::BufferCreateInfo bufferCI{};
    bufferCI.setSize(sizeof(rows))
            .setUsage(vk::BufferUsageFlagBits::eUniformBuffer)
            .setSharingMode(vk::SharingMode::eExclusive);
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    allocCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT;
    transforms_ = rhi::VmaBuffer(alloc, static_cast<VkBufferCreateInfo>(bufferCI), allocCI);
    std::memcpy(transforms_.mappedData(), rows.data(), sizeof(rows));

    transformsInfo_.setBuffer(transforms_.getHandle())
                    .setOffset(0)
                    .setRange(sizeof(rows));
}

std::vector<rhi::DescriptorWrite> Clearcoat::descriptorWrites() const {
    return {
        rhi::imageWrite("clearcoatMaps", mapInfos_),
        rhi::imageWrite("clearcoatSamplers", samplerInfos_),
        rhi::BufferWrite(
            "clearcoatTransforms",
            std::span<const vk::DescriptorBufferInfo>{&transformsInfo_, 1})
    };
}

} // namespace render