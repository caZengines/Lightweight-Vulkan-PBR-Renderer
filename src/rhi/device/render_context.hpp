#pragma once


#include <vulkan/vulkan_raii.hpp>

// Borrowed device handles. The owning VulkanDevice must outlive every copy.
struct RenderContext {
    vk::raii::PhysicalDevice& physicalDevice;
    vk::raii::Device&         device;
};
