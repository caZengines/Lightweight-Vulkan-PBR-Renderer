#pragma once
#include "app/camera_controller.hpp"
#include "app/action_context.hpp"
#include "app/config.hpp"
#include "app/demo_scene.hpp"
#include "config.hpp"
#include "platform/input.hpp"
#include "platform/log.hpp"
#include "render/frame/frame_input.hpp"
#include "render/material/material_registry.hpp"
#include "resource/gpu/sampler.hpp"
#include "rhi/memory/vma_allocator.hpp"
#include "rhi/device/vulkan_device.hpp"
#include "runtime.hpp"
#include "scene/camera_manager.hpp"
#include "scene/scene.hpp"
#include <memory>

namespace platform {
class Window;
}

namespace rhi {
class CommandPool;
class Surface;
class DebugMessenger;
class RhiFactory;
class DescriptorSetAllocator;
} // namespace rhi

namespace resource {
class UploadQueue;
class AssetRegistry;
class ResourceRegistry;
class ShaderLibrary;
} // namespace resource

namespace render {
class DescriptorSetLayoutLibrary;
class Renderer;
} // namespace render

namespace app {

// owns every subsystem and assembles them
// bottom-up (rhi → resource → render services → content). run() only wires
// the loop and forwards — all assembly happens in the constructor.
//
// Destruction discipline (C++ destroys members in reverse declaration order):
// every member that transitively holds GPU resources — VMA allocations
// (scene_ → InstanceBuffer → VmaBuffer) or descriptor sets (materials' Set-1,
// the renderer's per-frame Set-0) — must stay declared AFTER the owners they
// depend on (vulkanDevice_/vmaContext_ and, now, descriptorSetAllocator_).
// Declaring a GPU-resource holder above them means the allocator dies first and
// VMA asserts with "Some allocations were not freed before destruction" at exit.
class App final {
public:
    App();
    ~App();

    void run();

private:
    // Assembly steps, bottom-up.
    void initWindow();
    void initRhi();         // device, VMA, factories/messengers, command pools
    void initActionContext();
    void initResources();   // upload queue, registry, asset registry
    void initSamplers();
    void initContent();     // DemoScene: materials + scene objects
    void initRender();      // descriptor layout/pool, material sets, renderer

    render::FrameInput makeFrameInput() const ;

    // --- configuration, window & input (Layer 1) ---
    Config                            config_{};
    platform::Input                   input_{};
    std::unique_ptr<platform::Window> window_;
    platform::FileLog                 fileLog{config_.logPath, /*truncate=*/true};

    // --- camera: scene-layer math + app-side input mapping ---
    scene::CameraManager                       cameraManager_{};
    ActionContext                              actions_{};
    Runtime                                    runtime_{};
    CameraController                           cameraController_{cameraManager_};

    // --- rhi (Layer 0) ---
    rhi::VulkanDevice                           vulkanDevice_{};
    std::unique_ptr<rhi::VmaContext>            vmaContext_;
    std::unique_ptr<rhi::DebugMessenger>        debugMessenger_;
    std::unique_ptr<rhi::Surface>               surface_;
    std::unique_ptr<rhi::RhiFactory>            rhiFactory_;
    std::unique_ptr<rhi::CommandPool>           graphicsCommandPool_;
    std::unique_ptr<rhi::CommandPool>           computeCommandPool_;
    std::unique_ptr<rhi::CommandPool>           transientCommandPool_;

    // --- resource (Layer 2) ---
    std::unique_ptr<resource::UploadQueue>       uploadQueue_;
    std::unique_ptr<resource::AssetRegistry>     assetRegistry_;
    std::unique_ptr<resource::ResourceRegistry>  resourceRegistry_;
    std::unique_ptr<Sampler>                     albedoSampler_;
    std::unique_ptr<Sampler>                     normalSampler_;
    std::unique_ptr<Sampler>                     environmentSampler_;
    std::unique_ptr<Sampler>                     hdrSampler_; 
    std::unique_ptr<resource::ShaderLibrary>     shaderLibrary_;
    // Owns the reflected descriptor layouts shared by material/frame sets and
    // pipeline layouts. Declared before the pool and renderer so it outlives
    // every descriptor set and pipeline layout that references them.
    std::unique_ptr<render::DescriptorSetLayoutLibrary> setLayoutLibrary_;
    
    // The descriptor pool lives in rhi but is owned here: it must outlive both
    // the material sets (referenced by Material) and the renderer's per-frame
    // sets.  Declaration order below is what guarantees that.
    std::unique_ptr<rhi::DescriptorSetAllocator> descriptorSetAllocator_;

    // Owns every Material and its stable id. Declared before scene_ so the
    // materials outlive the SceneObjects that point at them, and after
    // descriptorSetAllocator_ so the Set-1 handles they name stay valid.
    render::MaterialRegistry                    materialRegistry_;

    // --- scene data (filled by DemoScene) ---
    scene::Scene                                 scene_{};

    // --- content & frame orchestration (after the pool, per the rule above) ---
    DemoScene                                    demoScene_{config_, scene_};
    std::unique_ptr<render::Renderer>            renderer_;
};

}  // namespace app
