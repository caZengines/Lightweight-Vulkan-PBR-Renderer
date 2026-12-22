#pragma once


#include "vulkan/vulkan.hpp"

namespace render {

// Dynamic-rendering attachments for the scene pass of one frame.
// Owned by Renderer and recreated with the swapchain; borrowed by
// CommandRecorder, Pass implementations, and pipeline selection.
struct SceneTarget {
    vk::Image     colorImage = nullptr;
    vk::ImageView colorView  = nullptr;
    vk::Image     resolveImage = nullptr;
    vk::ImageView resolveView = nullptr;
    vk::Image     depthImage = nullptr;
    vk::ImageView depthView  = nullptr;

    vk::Extent2D extent{};
    vk::Format   colorFormat = vk::Format::eUndefined;
    vk::Format   depthFormat = vk::Format::eUndefined;
    vk::SampleCountFlagBits samples = vk::SampleCountFlagBits::e1;

    [[nodiscard]] bool valid() const noexcept {
        return colorImage && colorView &&
               depthImage && depthView &&
               (samples == vk::SampleCountFlagBits::e1 ||
                (resolveImage && resolveView)) &&
               extent.width > 0 && extent.height > 0 &&
               colorFormat != vk::Format::eUndefined &&
               depthFormat != vk::Format::eUndefined;
    }
};

// Acquired swapchain image for one frame.
// Owned by rhi::Swapchain; borrowed by CommandRecorder and output passes.
struct PresentTarget {
    vk::Image     image  = nullptr;
    vk::ImageView view   = nullptr;

    vk::Extent2D extent{};
    vk::Format   format = vk::Format::eUndefined;

    [[nodiscard]] bool valid() const noexcept {
        return image && view &&
               extent.width > 0 && extent.height > 0 &&
               format != vk::Format::eUndefined;
    }
};

}  // namespace render
