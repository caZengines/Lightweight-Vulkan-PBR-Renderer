#pragma once

#include <array>
#include <cstdint>
#include <span>


#include <vulkan/vulkan_raii.hpp>

#include <glm/glm.hpp>

#include "rhi/descriptor/descriptor_set_allocator.hpp"
#include "rhi/memory/vma_allocator.hpp"

namespace resource {
class UploadQueue;
}

namespace render {

// Per-particle state; layout mirrored by shaders/compute/compute.slang
// (Particle: float4 position / float4 velocity / float4 color).
struct Particle {
    glm::vec4 position{0.0f, 0.0f, 0.0f ,1.0f};
    glm::vec4 velocity{0.0f};
    glm::vec4 color{1.0f};
};
static_assert(sizeof(Particle) == 12 * sizeof(float),
              "Particle must stay 48 bytes: three float4 fields, one struct stride");

// Threads per workgroup assumed by dispatchSize(); the compute shader's
// [numthreads] must match.
inline constexpr uint32_t kParticlesPerGroup = 256;

// Double-buffered particle state for one compute dispatch per frame.
//
// Buffers (ping-pong): parity flips after every dispatch, so the read side is
// buffers_[p] and the write side buffers_[p ^ 1]. The state forms ONE chain
// across frames; a buffer pair per frame slot would run two independent
// simulations that drift apart.
//
// Descriptor sets: 2 — one read/write direction per frame
// slot. and per-slot sets keep descriptor updates legal
// if the pass ever rewrites its bindings between frames.
//
// Synchronization: call recordBarrier() before recording the dispatch. It orders
// this dispatch after the previous one on the same queue, which is both the
// read-after-write (fresh state) and write-after-read (buffer reuse) dependency.
class ComputeResources final {
public:
    static constexpr uint32_t kDefaultParticleCount = 12288;

    ComputeResources() = default;
    ~ComputeResources();

    ComputeResources(const ComputeResources&) = delete;
    ComputeResources& operator=(const ComputeResources&) = delete;
    ComputeResources(ComputeResources&&) = delete;
    ComputeResources& operator=(ComputeResources&&) = delete;

    // set2Layout/set2Bindings are the reflected set-2 table, which owns the
    // binding names the descriptor writes resolve against. frameSlotCount must
    // be render::kMaxFramesInFlight (the allocator budget is sized for it).
    void init(vk::raii::Device& device,
              rhi::DescriptorSetAllocator& descriptorSets,
              resource::UploadQueue& queue,
              const vk::DescriptorSetLayout& set2Layout,
              std::span<const rhi::DescriptorBinding> set2Bindings,
              uint32_t frameSlotCount,
              uint32_t particleCount = kDefaultParticleCount);

    [[nodiscard]] bool ready() const noexcept { return particleCount_ != 0; }

    // Descriptor set for the dispatch about to be recorded in `frameSlot`
    // (Renderer::FrameContext::frameIndex): reads the previous state, writes the
    // next one.
    [[nodiscard]] vk::DescriptorSet currentSet(uint32_t frameSlot) const;
    [[nodiscard]] vk::Buffer currentReadBuffer() const noexcept {
        return buffers_[parity_].getHandle();
    }
    [[nodiscard]] vk::Buffer currentWriteBuffer() const noexcept {
        return buffers_[parity_ ^ 1u].getHandle();
    }

    [[nodiscard]] uint32_t particleCount() const noexcept { return particleCount_; }
    [[nodiscard]] vk::Extent3D dispatchSize() const noexcept {
        return {(particleCount_ + kParticlesPerGroup - 1u) / kParticlesPerGroup, 1, 1};
    }

    // compute -> compute memory barrier. Recorded once per frame before the
    // dispatch; it also covers the previous frame's dispatch, which may still be
    // in flight while the CPU records this one.
    static void recordBarrier(vk::raii::CommandBuffer& cmd);

    // Switch to the buffer this dispatch wrote.
    void advance() noexcept { parity_ ^= 1u; }

private:
    void createStorageBuffers(resource::UploadQueue& queue, uint32_t particleCount);
    void createDescriptorSets(const vk::DescriptorSetLayout& set2Layout,
                              std::span<const rhi::DescriptorBinding> set2Bindings,
                              vk::DeviceSize bufferSize,
                              uint32_t frameSlotCount);
    void releaseSets() noexcept;

    struct SharedSets {
        std::array<vk::DescriptorSet, 2>    handles{};
        std::array<rhi::DescriptorSetId, 2> ids{};
    };

    vk::raii::Device*                   device_ = nullptr;
    rhi::DescriptorSetAllocator*        descriptorSets_ = nullptr;

    std::array<rhi::VmaBuffer, 2>       buffers_;
    SharedSets                          frameSets_;
    uint32_t                            frameSlotCount_ = 0;
    uint32_t                            particleCount_ = 0;
    uint32_t                            parity_ = 0;
};

}  // namespace render
