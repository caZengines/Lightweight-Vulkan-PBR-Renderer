#pragma once

#include "render/frame/render_target.hpp"
#include "rhi/memory/vma_allocator.hpp"

#include <vulkan/vulkan_raii.hpp>

namespace rhi { class RhiFactory; }

namespace render {

[[nodiscard]] vk::SampleCountFlagBits chooseSceneSamples(
    const vk::raii::PhysicalDevice& device, uint32_t requested);

// Owns one shared HDR/depth target. Replace only after all users have drained.
class SceneAttachments final {
public:
    SceneAttachments(VmaAllocator alloc, const rhi::RhiFactory& factory,
                     vk::Extent2D extent, vk::SampleCountFlagBits samples);

    [[nodiscard]] const SceneTarget& target() const noexcept { return target_; }

private:
    rhi::VmaImage color_;
    rhi::VmaImage depth_;
    rhi::VmaImage resolve_;
    vk::raii::ImageView colorView_ = nullptr;
    vk::raii::ImageView depthView_ = nullptr;
    vk::raii::ImageView resolveView_ = nullptr;
    SceneTarget target_{};
};

}  // namespace render
