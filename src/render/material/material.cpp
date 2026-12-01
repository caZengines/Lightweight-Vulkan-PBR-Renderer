#include "platform/log.hpp"
#include "render/material/material.hpp"
#include "render/material/material_extension.hpp"
#include "render/material/material_pipeline_key.hpp"
#include "resource/asset/resource_registry.hpp"
#include "resource/import/gltf_importer.hpp"  
#include "rhi/descriptor/descriptor_write.hpp"
#include "rhi/memory/vma_allocator.hpp"
#include "vulkan/vulkan.hpp"
#include <string>

namespace render {

MaterialPipelineKey makeMaterialPipelineKey(const resource::MaterialData& data) {
    MaterialPipelineKey key = 0;
    if (data.extensions && data.extensions->clearcoat &&
        data.extensions->clearcoat->factor > 0.0f) {
        key |= kClearcoatBit;
    }
    for (size_t i = 0; i < resource::kMaterialSlotCount; ++i) {
        const auto& slot = data.slots[i];
        const auto  slotEnum = static_cast<resource::MaterialTextureSlot>(i);
        if(slot.texCoord > 1) {
            platform::LogLocator::get().write(platform::LogLevel::Warning,
                 "There are materials with texcrood greater than 1, which have been ignored by default");
            continue;
        }
        if(slot.hasTransform) key |= kTextureTransformBit;
        if((slot.texCoord != 1) || (slot.texture < 0)) continue;

        bool isActive = false;
        for(auto info : kActiveMaterialUvSlots) {
            if(info.second == slotEnum) {
                key |= 1u << static_cast<uint32_t>(info.first);
                isActive = true;
                break;
            }
        }
        if(!isActive) {
            platform::LogLocator::get().write(platform::LogLevel::Warning, 
                "[render] MaterialSlot enum " + std::to_string(i) + "non-specialized slot fixed to TEXCOORD_0"
            );
        }
    }
    return key;
}

Material::Material(MaterialId id, SlotHandles handles,
                   ClearcoatHandles clearcoatHandles,
                   const resource::MaterialData& data,
                   const Sampler& texSampler, const Sampler& norSampler,
                   const resource::ResourceRegistry& registry,
                   VmaAllocator alloc)
    : id_(id),
      handles_(std::move(handles)),
      texSamplerHandle_(texSampler.getSampler()),
      norSamplerHandle_(norSampler.getSampler()),
      clearcoat_(data.extensions && data.extensions->clearcoat
                     ? &*data.extensions->clearcoat
                     : nullptr,
                 std::move(clearcoatHandles), texSampler, norSampler, registry, alloc)
{
    // The slot enum is simultaneously the index into the source handles and into
    // both descriptor-value arrays.
    std::array<glm::vec4, 10> rows{};
    for (size_t i = 0; i < resource::kMaterialSlotCount; ++i) {
        const auto slot = static_cast<resource::MaterialTextureSlot>(i);

        const glm::mat3& m = data.slots[i].transform;
        rows[i * 2 + 0] = glm::vec4(m[0][0], m[1][0], m[2][0], 0.0f);
        rows[i * 2 + 1] = glm::vec4(m[0][1], m[1][1], m[2][1], 0.0f);

        // Null Object: a missing/empty handle falls back to the registry's
        // built-in 1x1 default textures.
        const resource::TextureGPU& texture =
            handles_[i].valid() ? registry.texture(handles_[i])
                                : (slot == resource::MaterialTextureSlot::Normal ? registry.defaultNormal()
                                                                       : registry.defaultAlbedo());

        mapInfos_[i].setImageView(texture.view())
                    .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);

        // Color-ish maps tile → repeat sampler; normal maps must clamp to edge.
        samplerInfos_[i].setSampler(slot == resource::MaterialTextureSlot::Normal ? norSamplerHandle_
                                                                       : texSamplerHandle_);
    }
    const vk::DeviceSize bufferSize = sizeof(rows);
    vk::BufferCreateInfo bufferCI{};
    bufferCI.setSize(bufferSize)
           .setUsage(vk::BufferUsageFlagBits::eUniformBuffer)
           .setSharingMode(vk::SharingMode::eExclusive);
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    allocCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT;
    texturesTransformBuffer_ = rhi::VmaBuffer(alloc, static_cast<VkBufferCreateInfo>(bufferCI), allocCI);
    std::memcpy(texturesTransformBuffer_.mappedData(), rows.data(), sizeof(rows));

    texturesTransformInfo_.setBuffer(texturesTransformBuffer_.getHandle())
                      .setOffset(0)
                      .setRange(bufferSize);

    pcBlock_.baseColorFactor = data.baseColorFactor;
    pcBlock_.metallicFactor  = data.metallic;
    pcBlock_.roughnessFactor = data.roughness;
    pcBlock_.emissiveFactor  = glm::vec4(data.emissiveFactor, 0.0f);
    pcBlock_.normalScale     = data.normalScale;
    pcBlock_.occlusionStrength = data.occlusionStrength;
    pcBlock_.alphaMaskCutoff = data.alphaCutoff;
    pcBlock_.flags          |= data.alphaMode == resource::AlphaMode::Mask ? 1u : 0u;
    alphaMode_               = data.alphaMode;

    if (data.extensions && data.extensions->clearcoat) {
        const resource::ClearcoatData& cc = *data.extensions->clearcoat;
        pcBlock_.clearcoatFactor      = cc.factor;
        pcBlock_.clearcoatRoughness   = cc.roughness;
        pcBlock_.clearcoatNormalScale = cc.normalScale;

        // Bits 1..3 select TEXCOORD_0/1 for the three clearcoat maps.
        pcBlock_.flags |= (cc.slots[0].texCoord == 1 ? 1u : 0u) << 1;
        pcBlock_.flags |= (cc.slots[1].texCoord == 1 ? 1u : 0u) << 2;
        pcBlock_.flags |= (cc.slots[2].texCoord == 1 ? 1u : 0u) << 3;
    }

    pipelineKey_ = makeMaterialPipelineKey(data);
}

Material::~Material() = default;

std::vector<rhi::DescriptorWrite> Material::descriptorWrites() const {
    // Set 1: base material arrays plus the three clearcoat bindings. Every
    // material writes every binding, including the default clearcoat state.
    std::vector<rhi::DescriptorWrite> writes{
        rhi::imageWrite("maps",     mapInfos_),
        rhi::imageWrite("samplers", samplerInfos_),
        rhi::BufferWrite("textureTransforms",
             std::span<const vk::DescriptorBufferInfo>{&texturesTransformInfo_, 1})
    };

    auto clearcoatWrites = clearcoat_.descriptorWrites();
    writes.insert(writes.end(), clearcoatWrites.begin(), clearcoatWrites.end());
    return writes;
}

void Material::attachSet(rhi::DescriptorSetId id, vk::DescriptorSet handle) {
    descriptorSetId_ = id;
    descriptorSet_   = handle;
}

} // namespace render