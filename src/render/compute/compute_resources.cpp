#include "render/compute/compute_resources.hpp"

#include "resource/gpu/upload_queue.hpp"
#include "rhi/descriptor/descriptor_write.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"
#include "vulkan/vulkan.hpp"

#include <glm/gtc/constants.hpp>

#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

glm::vec3 hsvToRgb(glm::vec3 c) {
    glm::vec4 K = glm::vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    glm::vec3 p = glm::abs(glm::fract(glm::vec3(c.x) + glm::vec3(K.x, K.y, K.z)) * 6.0f -
                           glm::vec3(K.w));
    return glm::vec3(c.z) * glm::mix(glm::vec3(K.x),
                                     glm::clamp(p - glm::vec3(K.x), 0.0f, 1.0f), c.y);
}

// Deterministic seed: the same scene every run, so a golden-frame comparison
// stays meaningful.
std::vector<render::Particle> makeInitialParticles(uint32_t count) {
    std::mt19937 rng(1337);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    std::vector<render::Particle> particles(count);
    for (auto& particle : particles) {
        const float u1 = dist(rng);
        const float u2 = dist(rng);

        // particle.position = glm::vec4(
        //     (dist(rng) - 0.5f) * 2.0f,          // x: [-1, 1]
        //     (dist(rng) - 0.5f) * 2.0f,          // y: [-1, 1]
        //      (dist(rng) - 0.5f) * 2.0f,         // z: [-1, 1]
        //     1.0f
        // );
        particle.position = glm::vec4( 
                       0.2f + (dist(rng) - 0.5f) * 2.0f * 0.5,
                       -0.2f + (dist(rng) - 0.5f) * 2.0f * 0.5,
                       0.2f + (dist(rng) - 0.5f) * 2.0f * 0.5,
                       1.0f);
    }
    return particles;
}

// The set-2 table carries reflected binding names; resolve them by binding
// number so renaming the shader variables does not break the writes.
std::string_view nameOfBinding(std::span<const rhi::DescriptorBinding> table, uint32_t binding) {
    for (const rhi::DescriptorBinding& entry : table) {
        if (entry.vk.binding == binding) return entry.name;
    }
    throw std::runtime_error("compute set 2 declares no binding " + std::to_string(binding));
}

}  // namespace

namespace render {

ComputeResources::~ComputeResources() {
    releaseSets();
}

void ComputeResources::init(vk::raii::Device& device,
                            rhi::DescriptorSetAllocator& descriptorSets,
                            resource::UploadQueue& queue,
                            const vk::DescriptorSetLayout& set2Layout,
                            std::span<const rhi::DescriptorBinding> set2Bindings,
                            uint32_t frameSlotCount,
                            uint32_t particleCount) {
    if (particleCount == 0) {
        throw std::invalid_argument("ComputeResources requires at least one particle");
    }
    if (frameSlotCount == 0) {
        throw std::invalid_argument("ComputeResources requires at least one frame slot");
    }
    if(!frameSets_.handles.empty()) releaseSets();
    device_ = &device;
    descriptorSets_ = &descriptorSets;

    createStorageBuffers(queue, particleCount);
    createDescriptorSets(set2Layout, set2Bindings, sizeof(Particle) * particleCount_,
                         frameSlotCount);
}

void ComputeResources::createStorageBuffers(resource::UploadQueue& queue, uint32_t particleCount) {
    const std::vector<Particle> initial = makeInitialParticles(particleCount);
    const vk::DeviceSize bufferSize = sizeof(Particle) * initial.size();

    // eTransferDst: uploadBuffer() stages a copy into this buffer; StorageBuffer
    // is what the compute shader binds. Both parities start from the same state,
    // so whichever one is read first is valid.
    constexpr vk::BufferUsageFlags usage =
        vk::BufferUsageFlagBits::eStorageBuffer | vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eVertexBuffer;
    for (rhi::VmaBuffer& buffer : buffers_) {
        buffer = queue.uploadBuffer(initial.data(), bufferSize, usage);
    }

    particleCount_ = particleCount;
    parity_ = 0;
}

void ComputeResources::createDescriptorSets(const vk::DescriptorSetLayout& set2Layout,
                                            std::span<const rhi::DescriptorBinding> set2Bindings,
                                            vk::DeviceSize bufferSize,
                                            uint32_t frameSlotCount) {
    const std::string_view readName = nameOfBinding(set2Bindings, 0);
    const std::string_view writeName = nameOfBinding(set2Bindings, 1);
    frameSlotCount_ = frameSlotCount;

    // Each frame slot owns both directions of the same buffer pair: slot[p]
    // reads buffers_[p] and writes buffers_[p ^ 1]. Parity alone selects the
    // direction of the frame being recorded.
    for (uint32_t p = 0; p < 2; ++p) {
        const auto allocated = descriptorSets_->allocate(set2Layout, set2Bindings);

        vk::DescriptorBufferInfo readInfo;
        readInfo.setBuffer(buffers_[p].getHandle()).setOffset(0).setRange(bufferSize);
        vk::DescriptorBufferInfo writeInfo;
        writeInfo.setBuffer(buffers_[p ^ 1u].getHandle()).setOffset(0).setRange(bufferSize);

        const std::array<vk::DescriptorBufferInfo, 1> readInfos{readInfo};
        const std::array<vk::DescriptorBufferInfo, 1> writeInfos{writeInfo};
        const std::array<rhi::DescriptorWrite, 2> writes{
            rhi::bufferWrite(readName, readInfos),
            rhi::bufferWrite(writeName, writeInfos),
        };

        rhi::DescriptorWriter writer(*device_, allocated.set, set2Bindings);
        writer.writeAll(writes);
        writer.flush();

        frameSets_.ids[p]     = allocated.id;
        frameSets_.handles[p] = allocated.set;
    }
}

vk::DescriptorSet ComputeResources::currentSet(uint32_t frameSlot) const {
    if (frameSlot >= frameSlotCount_) {
        throw std::out_of_range("ComputeResources::currentSet: frame slot " +
                                std::to_string(frameSlot) + " >= " +
                                std::to_string(frameSlotCount_));
    }
    return frameSets_.handles[parity_];
}

void ComputeResources::releaseSets() noexcept {
    if (descriptorSets_ == nullptr) return;
    for (rhi::DescriptorSetId& id : frameSets_.ids) {
        if (descriptorSets_->alive(id)) descriptorSets_->release(id);
        id = rhi::kInvalidDescriptorSet;
    }
    frameSets_.handles = {};
    frameSlotCount_ = 0;
    descriptorSets_ = nullptr;
}

void ComputeResources::recordBarrier(vk::raii::CommandBuffer& cmd) {
    vk::MemoryBarrier2 barrier;
    barrier.setSrcStageMask(vk::PipelineStageFlagBits2::eComputeShader)
           .setSrcAccessMask(vk::AccessFlagBits2::eShaderRead |
                             vk::AccessFlagBits2::eShaderWrite)
           .setDstStageMask(vk::PipelineStageFlagBits2::eComputeShader)
           .setDstAccessMask(vk::AccessFlagBits2::eShaderRead |
                             vk::AccessFlagBits2::eShaderWrite);

    vk::DependencyInfo dependency;
    dependency.setDependencyFlags({}).setMemoryBarriers(barrier);
    cmd.pipelineBarrier2(dependency);
}

}  // namespace render
