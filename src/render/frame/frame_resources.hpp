#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>


#include <vulkan/vulkan_raii.hpp>

#include "rhi/descriptor/descriptor_set_allocator.hpp"
#include "rhi/memory/vma_allocator.hpp"
#include "render/frame/frame_input.hpp"

namespace rhi {
class CommandPool;
} //namespace rhi


namespace render {

// Frames allowed to be in flight simultaneously.
inline constexpr uint32_t kMaxFramesInFlight = 2;

// Owns everything that lives for kMaxFramesInFlight rotations: per-frame UBO
// buffers, per-frame Set-0 descriptor sets, command buffers, and all
// synchronization primitives (binary + timeline semaphores, fences).
class FrameResources final {
public:
    FrameResources() = default;
    ~FrameResources();

    // The descriptor allocator must outlive these per-slot allocations.
    void init(vk::raii::Device& device,
              rhi::CommandPool& graphicsPool,
              VmaAllocator alloc,
              rhi::DescriptorSetAllocator& descriptorSets,
              const vk::DescriptorSetLayout& set0Layout,
              std::span<const rhi::DescriptorBinding> set0Bindings);

    // Requires an idle device. Present-wait semaphores are indexed by image.
    void recreateSync(uint32_t newImageCount);

    // Only update a slot after its fence signals.
    void update(uint32_t frame, const FrameInput& input);

    [[nodiscard]] vk::raii::CommandBuffer& commandBuffer(uint32_t frame) { return commandBuffers_[frame]; }
    [[nodiscard]] const vk::raii::Fence&     inFlightFence(uint32_t frame) const { return inFlightFences_[frame]; }
    [[nodiscard]] const vk::raii::Semaphore& presentComplete(uint32_t frame) const { return presentComplete_[frame]; }
    [[nodiscard]] const vk::raii::Semaphore& presentWait(uint32_t imageIndex) const { return presentWait_[imageIndex]; }
    [[nodiscard]] const vk::raii::Semaphore& renderTimeline() const { return renderTimeline_; }

    [[nodiscard]] vk::DescriptorSet descriptorSet(uint32_t frame) const { return perFrameSetHandles_[frame]; }

    // Monotonic within one swapchain generation.
    [[nodiscard]] uint64_t nextSignalValue() { return ++frameCount_; }

private:
    void updateEnvironment(uint32_t frame, const EnvironmentView& environment);
    void updateLights(uint32_t frame, std::span<const GpuLight> lights);
    void createFrameBuffers(VmaAllocator alloc);
    void createCommandBuffers(rhi::CommandPool& graphicsPool);
    void createSyncObjects(uint32_t imageCount);
    void createPerFrameSets(rhi::DescriptorSetAllocator& descriptorSets,
                            const vk::DescriptorSetLayout& set0Layout,
                            std::span<const rhi::DescriptorBinding> set0Bindings);

    vk::raii::Device*                     device_ = nullptr;  // non-owning, set by init()
    rhi::DescriptorSetAllocator*          descriptorSets_ = nullptr;  // non-owning

    std::vector<rhi::VmaBuffer>           uniformBuffers_;
    struct LightSlot {
        rhi::VmaBuffer buffer;
        std::vector<GpuLight> uploaded;
    };
    std::array<EnvironmentView, kMaxFramesInFlight> environments_{};
    std::array<LightSlot, kMaxFramesInFlight> lightSlots_{};
    std::vector<rhi::DescriptorSetId>     perFrameSetIds_;
    std::vector<vk::DescriptorSet>        perFrameSetHandles_;
    std::vector<vk::raii::CommandBuffer>  commandBuffers_;

    std::vector<vk::raii::Semaphore>      presentComplete_;               // per frame-in-flight
    std::vector<vk::raii::Semaphore>      presentWait_;                   // per swapchain image
    vk::raii::Semaphore                   renderTimeline_      = nullptr; // signal = ++frameCount_
    std::vector<vk::raii::Fence>          inFlightFences_;

    uint64_t                              frameCount_ = 0;
};

}  // namespace render
