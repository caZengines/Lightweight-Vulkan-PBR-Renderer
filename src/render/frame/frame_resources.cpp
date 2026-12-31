#include "render/frame/frame_resources.hpp"

#include "render/frame/frame_uniforms.hpp"
#include "rhi/command/command_pool.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace render {

FrameResources::~FrameResources() {
    if (descriptorSets_ == nullptr) return;
    for (const auto id : perFrameSetIds_) {
        if (descriptorSets_->alive(id)) descriptorSets_->release(id);
    }
    perFrameSetIds_.clear();
    perFrameSetHandles_.clear();
}

void FrameResources::init(vk::raii::Device& device,
                          rhi::CommandPool& graphicsPool,
                          VmaAllocator alloc,
                          rhi::DescriptorSetAllocator& descriptorSets,
                          const vk::DescriptorSetLayout& set0Layout,
                          std::span<const rhi::DescriptorBinding> set0Bindings,
                          uint32_t imageCount) {
    device_          = &device;
    descriptorSets_  = &descriptorSets;
    createFrameBuffers(alloc);
    createPerFrameSets(descriptorSets, set0Layout, set0Bindings);
    createCommandBuffers(graphicsPool);
    createSyncObjects(imageCount);
}

void FrameResources::recreateSync(uint32_t newImageCount) {
    // Mirrors the pre-split Renderer::recreateAfterResize / destroySyncObjects
    // pair exactly: counter resets, everything but UBOs/sets/cmds rebuilt.
    device_->waitIdle();
    frameCount_ = 0;
    presentComplete_.clear();
    presentWait_.clear();
    renderTimeline_ = nullptr;
    inFlightFences_.clear();
    createSyncObjects(newImageCount);
}

void FrameResources::createFrameBuffers(VmaAllocator alloc) {
    const vk::DeviceSize bufferSize = sizeof(UniformBufferObject);
    vk::BufferCreateInfo bufferCI{};
    bufferCI.setSize(bufferSize)
           .setUsage(vk::BufferUsageFlagBits::eUniformBuffer)
           .setSharingMode(vk::SharingMode::eExclusive);
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    allocCI.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    allocCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                    VMA_ALLOCATION_CREATE_MAPPED_BIT;

    uniformBuffers_.clear();
    uniformBuffers_.reserve(kMaxFramesInFlight);
    for (uint32_t i = 0; i < kMaxFramesInFlight; ++i) {
        uniformBuffers_.emplace_back(alloc, static_cast<const VkBufferCreateInfo&>(bufferCI), allocCI);
    }

    bufferCI.setSize(kMaxLights * sizeof(GpuLight))
            .setUsage(vk::BufferUsageFlagBits::eStorageBuffer);
    for (auto& slot : lightSlots_) {
        slot.buffer = rhi::VmaBuffer(alloc, static_cast<const VkBufferCreateInfo&>(bufferCI), allocCI);
        slot.uploaded.clear();
        slot.uploaded.reserve(kMaxLights);
    }
}

void FrameResources::updateLights(uint32_t frame, std::span<const GpuLight> lights) {
    if (lights.size() > kMaxLights) throw std::length_error("Light SSBO capacity exceeded");
    auto& slot = lightSlots_[frame];
    // Compare against CPU memory to avoid reads from write-combined mapped memory.
    if (lights.empty() || std::ranges::equal(slot.uploaded, lights)) return;
    std::memcpy(slot.buffer.mappedData(), lights.data(), lights.size_bytes());
    slot.uploaded.assign(lights.begin(), lights.end());
}

void FrameResources::createCommandBuffers(rhi::CommandPool& graphicsPool) {
    vk::CommandBufferAllocateInfo allocInfo{};
    allocInfo.setCommandPool(*graphicsPool.setCommandPool())
             .setLevel(vk::CommandBufferLevel::ePrimary)
             .setCommandBufferCount(kMaxFramesInFlight);
    commandBuffers_ = vk::raii::CommandBuffers(*device_, allocInfo);
}

void FrameResources::createSyncObjects(uint32_t imageCount) {
    vk::StructureChain<vk::SemaphoreCreateInfo, vk::SemaphoreTypeCreateInfo> timelineChain;
    timelineChain.get<vk::SemaphoreTypeCreateInfo>()
                 .setSemaphoreType(vk::SemaphoreType::eTimeline)
                 .setInitialValue(0);
    renderTimeline_ = vk::raii::Semaphore(*device_, timelineChain.get<vk::SemaphoreCreateInfo>());

    for (uint32_t i = 0; i < kMaxFramesInFlight; ++i) {
        vk::FenceCreateInfo fenceCI{};
        fenceCI.setFlags(vk::FenceCreateFlagBits::eSignaled);
        inFlightFences_.emplace_back(*device_, fenceCI);
        presentComplete_.emplace_back(*device_, vk::SemaphoreCreateInfo());
    }

    presentWait_.reserve(imageCount);
    for (uint32_t i = 0; i < imageCount; ++i) {
        presentWait_.emplace_back(*device_, vk::SemaphoreCreateInfo());
    }
}

void FrameResources::createPerFrameSets(rhi::DescriptorSetAllocator& descriptorSets,
                                        const vk::DescriptorSetLayout& set0Layout,
                                        std::span<const rhi::DescriptorBinding> set0Bindings) {
    const auto allocated = descriptorSets.allocate(set0Layout, set0Bindings, kMaxFramesInFlight);

    perFrameSetIds_.clear();
    perFrameSetHandles_.clear();
    perFrameSetIds_.reserve(allocated.size());
    perFrameSetHandles_.reserve(allocated.size());
    for (const auto& entry : allocated) {
        const auto& slot = lightSlots_[perFrameSetIds_.size()];
        perFrameSetIds_.emplace_back(entry.id);
        perFrameSetHandles_.emplace_back(entry.set);

        // Binding 3 stays fixed for the lifetime of this slot, even with zero lights.
        const vk::DescriptorBufferInfo info{slot.buffer.getHandle(), 0, kMaxLights * sizeof(GpuLight)};
        vk::WriteDescriptorSet write{};
        write.setDstSet(entry.set).setDstBinding(3)
             .setDescriptorType(vk::DescriptorType::eStorageBuffer).setBufferInfo(info);
        device_->updateDescriptorSets(write, {});
    }
}

}  // namespace render
