#pragma once
#include "platform/utils.hpp"

#include <cstdint>
#include <string>
#include <vector>


#include <vulkan/vulkan.hpp>

namespace app {

// every content-facing knob lives here —
// window setup, validation/device extensions, presentation, quality, paths.
struct Config {
    // --- Window ---
    uint32_t    width     = 1920;
    uint32_t    height    = 1080;
    std::string title     = "C' Vulkan";
    bool        resizable = true;

    // --- Device & validation ---
    bool enableValidationLayers =
#ifdef NDEBUG
        false;
#else
        true;
#endif
    std::vector<const char*> validationLayers = {"VK_LAYER_KHRONOS_validation"};
    // the ray-tracing extensions will be appended here later.
    std::vector<const char*> requiredDeviceExtensions = {
        vk::KHRSwapchainExtensionName,
        vk::KHRPresentId2ExtensionName,
        vk::EXTPresentTimingExtensionName,
        vk::KHRCalibratedTimestampsExtensionName
    };

    // --- Rendering quality / presentation ---
    // msaaSamples is clamped to device-supported counts at renderer assembly.
    uint32_t           msaaSamples            = 4;

    // --- runtime settings ---
    // An empty path selects the six LDR faces below.
    std::string hdrEnvironmentPath = "assets/environment/shudu_lake_2k.hdr";
    std::array<std::string, 6> skyboxFacePaths{
        "assets/skybox/right.jpg",   // +X
        "assets/skybox/left.jpg",    // -X
        "assets/skybox/top.jpg",     // +Y
        "assets/skybox/bottom.jpg",  // -Y
        "assets/skybox/front.jpg",   // +Z
        "assets/skybox/back.jpg"     // -Z
    };
    float skyboxIntensity         = 1.0f;
    float skyboxRotationDegrees   = 0.0f;

    // Absolute asset root (project root).
    std::string assetRoot;

    // Asset paths — stored relative, resolved to absolute in the constructor.
    std::string logPath           = "logs/engine.log";
    std::string modelPath         = "assets/models/2025_toyota_gr_supra_adro_widebody_kit.glb";
    std::string shaderPath        = "shaders/raster/slang.spv";
    std::string computeShaderPath = "shaders/compute/compute.spv";
    std::string iblShaderPath     = "shaders/compute/ibl.spv";
    std::string skyboxShaderPath  = "shaders/scene/skybox.spv";
    std::string tonemapShaderPath = "shaders/post_process/tonemap.spv";
    std::string uiShaderPath      = "shaders/ui/overlay.spv";
    std::vector<std::string> skyboxPaths{};

    Config() {
        assetRoot         = platform::PlatformUtils::assetRoot();
        logPath           = platform::PlatformUtils::assetPath(logPath);
        modelPath         = platform::PlatformUtils::assetPath(modelPath);
        shaderPath        = platform::PlatformUtils::assetPath(shaderPath);
        computeShaderPath = platform::PlatformUtils::assetPath(computeShaderPath);
        iblShaderPath     = platform::PlatformUtils::assetPath(iblShaderPath);
        skyboxShaderPath  = platform::PlatformUtils::assetPath(skyboxShaderPath);
        tonemapShaderPath = platform::PlatformUtils::assetPath(tonemapShaderPath);
        uiShaderPath      = platform::PlatformUtils::assetPath(uiShaderPath);
        if (!hdrEnvironmentPath.empty()) {
            hdrEnvironmentPath = platform::PlatformUtils::assetPath(hdrEnvironmentPath);
        }
        skyboxPaths       = platform::PlatformUtils::assetPath(std::span<const std::string>(skyboxFacePaths));
    }
};

}  // namespace app
