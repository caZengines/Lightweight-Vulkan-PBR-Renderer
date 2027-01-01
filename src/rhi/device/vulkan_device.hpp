#pragma once

#include "rhi/device/render_context.hpp"
#include <cstdint>
#include <vector>

#include <vulkan/vulkan_raii.hpp>

namespace rhi {

class VulkanDevice {
    public:
        struct CreateInfo{
            const char*                 appName;
            bool                        enableValidationLayers_;
            std::vector<const char*>    validationLayers_;
            std::vector<const char*>    requiredDeviceExtensions_;
            // Instance extensions required by the window system (GLFW), provided
            // by platform::Window.
            std::vector<const char*>    instanceExtensions_;
        };

        void init(const CreateInfo& info);

        vk::raii::Context           context_;
        vk::raii::Instance          instance       = nullptr;
        vk::raii::PhysicalDevice    physicalDevice = nullptr;
        vk::raii::Device            device         = nullptr;
        uint32_t                    graphicsQueueIndex = ~0;
        uint32_t                    transferQueueIndex = ~0;

        vk::raii::Queue             graphicsQueue  = nullptr;
        vk::raii::Queue             transferQueue  = nullptr;

        [[nodiscard]] RenderContext renderContext() noexcept {
            return { physicalDevice, device };
        }

    private:
        CreateInfo                  info_;
        void createInstance();
        void pickPhysicalDevice();
        bool isDeviceSuitable(vk::raii::PhysicalDevice const &physicalDevice);
        //void checkFeatureSupport();
        void createLogicalDevice();

        std::vector<const char*> GetRequiredExtension();
};

}  // namespace rhi
