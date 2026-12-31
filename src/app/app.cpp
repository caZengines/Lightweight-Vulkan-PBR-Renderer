#include "app/app.hpp"

#include "app/action_context.hpp"
#include "render/compute/panorama.hpp"
#include "app/game_loop.hpp"
#include "platform/window.hpp"
#include "platform/input.hpp"
#include "platform/log.hpp"
#include "render/frame/frame_input.hpp"
#include "rhi/command/command_pool.hpp"
#include "rhi/present/surface.hpp"
#include "rhi/device/render_context.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"
#include "rhi/descriptor/descriptor_set_allocator.hpp"
#include "rhi/device/debug_messenger.hpp"
#include "rhi/device/rhi_factory.hpp"
#include "resource/gpu/sampler.hpp"
#include "resource/gpu/upload_queue.hpp"
#include "resource/asset/asset_registry.hpp"
#include "resource/asset/resource_registry.hpp"
#include "resource/gpu/shader_library.hpp"
#include "render/descriptor/descriptor_budget.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/frame/frame_resources.hpp"   // kMaxFramesInFlight
#include "render/material/material.hpp"
#include "render/renderer.hpp"
#include "render/shader_layouts.hpp"
#include "render/shader_programs.hpp"
#include "scene/skybox.hpp"

#include "vulkan/vulkan.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>

namespace {

// Clamp the requested MSAA count to what the device supports for color
// attachments.
vk::SampleCountFlagBits pickMsaaCount(const vk::raii::PhysicalDevice& physicalDevice,
                                      uint32_t requested) {
    const auto supported =
        physicalDevice.getProperties().limits.framebufferColorSampleCounts;
    for (const uint32_t candidate : {64u, 32u, 16u, 8u, 4u, 2u}) {
        if (requested >= candidate &&
            (supported & static_cast<vk::SampleCountFlagBits>(candidate))) {
            return static_cast<vk::SampleCountFlagBits>(candidate);
        }
    }
    return vk::SampleCountFlagBits::e1;
}

}  // namespace

namespace app {

App::App() {
     if (!fileLog.isOpen()) {
         platform::LogLocator::initialize();
         platform::LogLocator::get().write(
             platform::LogLevel::Error, "failed to open logs/engine.log");
     } else {
         platform::LogLocator::provide(&fileLog);
     }
    platform::LogLocator::get().write(platform::LogLevel::Info, "started");
    initWindow();
    initRhi();
    initActionContext();
    initResources();
    initSamplers();
    initContent();
    initRender();
}

App::~App() {
    platform::LogLocator::get().write(platform::LogLevel::Info, "[App] start clean");
    // Stop rendering and wait for the device before the scene releases its GPU
    // buffers: command buffers submitted by the last frame may still reference
    // them, so destroying the scene first is a validation error even though the

    // renderer is about to be destroyed.
    if (renderer_) {
        platform::LogLocator::get().write(platform::LogLevel::Info, "[App] renderer start clean");
        renderer_->cleanup();
    }
    if (scene_.isValid()) {
        platform::LogLocator::get().write(platform::LogLevel::Info, "[App] scene start clean");
        scene_.clear();
    }
    input_.detach(*window_);
    window_.reset();   // destroys the GLFW window and terminates GLFW
    fileLog.flush();
    // The file log is a member of App; the exception handler in main runs after
    // ~App has returned, so detach the locator before it becomes dangling.
    platform::LogLocator::provide(nullptr);
}

void App::run() {
    GameLoop loop(*window_, input_);
    loop.setUpdate([this](float deltaTime) {
        actions_.update(input_);
        runtime_.update(actions_, deltaTime);
        cameraController_.update(actions_, input_, deltaTime);
    });
    loop.setFrame([this] {
        if (auto frame = renderer_->beginFrame(makeFrameInput())) {
            // Scene produces the draw list (cached; no per-frame allocation).
            renderer_->record(*frame, scene_.collectRenderItems());
            renderer_->endFrame(*frame);
            return true;
        }
        return false;
    });
    loop.run();
    vulkanDevice_.device.waitIdle();
}

void App::initWindow() {
    platform::WindowConfig windowConfig;
    windowConfig.width     = config_.width;
    windowConfig.height    = config_.height;
    windowConfig.title     = config_.title.c_str();
    windowConfig.resizable = config_.resizable;
    window_ = std::make_unique<platform::Window>(windowConfig);
    cameraController_.setWindow(*window_);   // title feedback for camera hotkeys

    // Event hooks → input mapping / renderer notification.
    window_->onFramebufferResize = [this](uint32_t /*width*/, uint32_t /*height*/) {
        if (renderer_) renderer_->framebufferResized = true;
    };
    input_.attach(*window_);
}

void App::initRhi() {
    rhi::VulkanDevice::CreateInfo deviceInfo;
    deviceInfo.requiredDeviceExtensions_ = config_.requiredDeviceExtensions;
    deviceInfo.appName = "No Engine";
    deviceInfo.enableValidationLayers_ = config_.enableValidationLayers;
    deviceInfo.validationLayers_       = config_.validationLayers;
    deviceInfo.instanceExtensions_ = window_->requiredInstanceExtensions();
    vulkanDevice_.init(deviceInfo);

    vmaContext_ = std::make_unique<rhi::VmaContext>(*vulkanDevice_.physicalDevice,
                                                    *vulkanDevice_.device,
                                                    *vulkanDevice_.instance);
    // Factories/managers are constructed once here and injected — no reachable
    // globals left in the rendering path.
    rhiFactory_    = std::make_unique<rhi::RhiFactory>(vulkanDevice_.physicalDevice, vulkanDevice_.device);

    debugMessenger_ = std::make_unique<rhi::DebugMessenger>(vulkanDevice_.instance,
                                                            config_.enableValidationLayers);
    surface_        = std::make_unique<rhi::Surface>(vulkanDevice_.instance, *window_);

    graphicsCommandPool_ = std::make_unique<rhi::CommandPool>(
        vulkanDevice_.device, vulkanDevice_.graphicsQueueIndex,
        std::move(vulkanDevice_.graphicsQueue), vk::CommandPoolCreateFlagBits::eResetCommandBuffer
    );

    // Transient pool = one-shot uploads (UploadQueue). It must live on the
    // GRAPHICS queue family: mipmap generation records vkCmdBlitImage and
    // fragment-stage barriers, which transfer-only families cannot execute.
    vk::raii::Queue transientQueue(vulkanDevice_.device.getQueue(vulkanDevice_.graphicsQueueIndex, 0));
    transientCommandPool_ = std::make_unique<rhi::CommandPool>(
        vulkanDevice_.device, vulkanDevice_.graphicsQueueIndex, std::move(transientQueue),
        vk::CommandPoolCreateFlagBits::eResetCommandBuffer
        | vk::CommandPoolCreateFlagBits::eTransient);
}

void App::initActionContext() {
    using K = platform::Key;  using MB = platform::MouseButton;
    using F = ModifierFlag;   using A = Action;
    using T = Trigger;        using M = Mode;
    actions_.bind(MB::Right,  F::Shift, A::toggleCameraControlMode, T::Hold, M::Default);
    actions_.bind(MB::Middle, F::Shift, A::cameraPan, T::Hold, M::Default);
    actions_.bind(MB::Middle, A::OrbitalRotation, T::Hold, M::Default);
    actions_.bind(K::KP1, A::toggleClearcoat, T::OneShot, M::Default);
    actions_.bind(K::KP5, A::toggleProjection, T::OneShot, M::Default);
    actions_.bind(K::F6, A::toggleSkybox, T::OneShot, M::Default);

    // Roam movement — the action layer gates these to the walk gesture.
    actions_.bind(K::W, A::moveForward,  T::Hold, M::Walk);
    actions_.bind(K::A, A::moveLeft,     T::Hold, M::Walk);
    actions_.bind(K::S, A::moveBackward, T::Hold, M::Walk);
    actions_.bind(K::D, A::moveRight,    T::Hold, M::Walk);
    actions_.bind(K::Q, A::moveUp,       T::Hold, M::Walk);
    actions_.bind(K::E, A::moveDown,     T::Hold, M::Walk);
}

void App::initResources() {
    uploadQueue_      = std::make_unique<resource::UploadQueue>(*transientCommandPool_, *rhiFactory_,
                                                                vmaContext_->getAllocator());
    resourceRegistry_ = std::make_unique<resource::ResourceRegistry>(vmaContext_->getAllocator(),
                                                                     *uploadQueue_, *rhiFactory_);
    assetRegistry_     = std::make_unique<resource::AssetRegistry>(*resourceRegistry_);
}

void App::initSamplers() {
    vk::PhysicalDeviceProperties properties = vulkanDevice_.physicalDevice.getProperties();
    vk::SamplerCreateInfo albedoInfo{};
    albedoInfo.setMagFilter(vk::Filter::eLinear).setMinFilter(vk::Filter::eLinear)
              .setAddressModeU(vk::SamplerAddressMode::eRepeat).setAddressModeV(vk::SamplerAddressMode::eRepeat).setAddressModeW(vk::SamplerAddressMode::eRepeat)
              .setMipmapMode(vk::SamplerMipmapMode::eLinear)
              .setMipLodBias(0.0f).setMaxLod(vk::LodClampNone).setMinLod(0.0f)
              .setAnisotropyEnable(vk::True)
              .setMaxAnisotropy(properties.limits.maxSamplerAnisotropy)
              .setCompareEnable(vk::False).setCompareOp(vk::CompareOp::eAlways)
              .setUnnormalizedCoordinates(vk::False)
              .setBorderColor(vk::BorderColor::eIntOpaqueBlack);
    albedoSampler_ = std::make_unique<Sampler>(vulkanDevice_.device, albedoInfo);

    vk::SamplerCreateInfo normalInfo{};
    normalInfo.setMagFilter(vk::Filter::eLinear).setMinFilter(vk::Filter::eLinear)
              .setAddressModeU(vk::SamplerAddressMode::eClampToEdge).setAddressModeV(vk::SamplerAddressMode::eClampToEdge).setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
              .setMipmapMode(vk::SamplerMipmapMode::eLinear)
              .setMipLodBias(0.0f).setMaxLod(vk::LodClampNone).setMinLod(0.0f)
              .setAnisotropyEnable(vk::True)
              .setMaxAnisotropy(properties.limits.maxSamplerAnisotropy)
              .setCompareEnable(vk::False).setCompareOp(vk::CompareOp::eAlways)
              .setUnnormalizedCoordinates(vk::False)
              .setBorderColor(vk::BorderColor::eIntOpaqueBlack);
    normalSampler_ = std::make_unique<Sampler>(vulkanDevice_.device, normalInfo);

    vk::SamplerCreateInfo environmentInfo{};
    environmentInfo.setMagFilter(vk::Filter::eLinear).setMinFilter(vk::Filter::eLinear)
                   .setAddressModeU(vk::SamplerAddressMode::eClampToEdge).setAddressModeV(vk::SamplerAddressMode::eClampToEdge).setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
                   .setMipmapMode(vk::SamplerMipmapMode::eLinear)
                   .setMipLodBias(0.0f).setMaxLod(vk::LodClampNone).setMinLod(0.0f)
                   .setAnisotropyEnable(vk::False)
                   .setMaxAnisotropy(1.0f)
                   .setUnnormalizedCoordinates(vk::False)
                   .setCompareEnable(vk::False)
                   .setBorderColor(vk::BorderColor::eFloatOpaqueBlack)
                   .setFlags({});
    environmentSampler_ = std::make_unique<Sampler>(vulkanDevice_.device, environmentInfo);

    vk::SamplerCreateInfo hdrInfo{};
    hdrInfo.setMagFilter(vk::Filter::eLinear).setMinFilter(vk::Filter::eLinear)
           .setAddressModeU(vk::SamplerAddressMode::eClampToEdge).setAddressModeV(vk::SamplerAddressMode::eClampToEdge).setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
           .setMipmapMode(vk::SamplerMipmapMode::eNearest)
           .setAnisotropyEnable(vk::False)
           .setCompareEnable(vk::False)
           .setUnnormalizedCoordinates(vk::False)
           .setBorderColor(vk::BorderColor::eFloatOpaqueBlack);
    hdrSampler_ = std::make_unique<Sampler>(vulkanDevice_.device, hdrInfo);
}

void App::initContent() {
    demoScene_.build(*albedoSampler_, *normalSampler_,
                     *assetRegistry_, *resourceRegistry_, *uploadQueue_,
                     materialRegistry_, vmaContext_->getAllocator());
}

void App::initEnvironment() {
    scene::Skybox skybox{};
    if (!config_.hdrEnvironmentPath.empty()) {
        skybox.environment = assetRegistry_->loadHdrCubemap(config_.hdrEnvironmentPath,
            [this](const resource::TextureGPU& source, const rhi::VmaImage& cube, uint32_t side) {
                auto context = vulkanDevice_.renderContext();
                render::convertPanorama(context, *rhiFactory_, uploadQueue_->pool(),
                                        *shaderLibrary_, *setLayoutLibrary_, config_.computeShaderPath,
                                        source, cube, side);
            });
    } else {
        std::array<std::string, 6> faces;
        if (config_.skyboxPaths.size() != faces.size() ||
            std::ranges::any_of(config_.skyboxPaths, [](const auto& path) { return path.empty(); })) {
            return;
        }
        std::ranges::copy(config_.skyboxPaths, faces.begin());
        resource::TextureDesc desc{};
        desc.format = vk::Format::eR8G8B8A8Srgb;
        skybox.environment = assetRegistry_->loadCubemap(faces, desc);
    }
    skybox.cubeMesh = assetRegistry_->loadMeshData("<skybox>#cube", scene_.skyboxCubeMeshData());
    scene_.setSkybox(std::move(skybox));
}

void App::initRender() {
    RenderContext rct = vulkanDevice_.renderContext();

    shaderLibrary_ = std::make_unique<resource::ShaderLibrary>(rct);

    // Set table: hand-made set 0 + reflected set 1+.
    setLayoutLibrary_ = std::make_unique<render::DescriptorSetLayoutLibrary>(
        rct, *shaderLibrary_, render::globalSetBindings());

    initEnvironment();

    render::ShaderPrograms programs{
        .material = {.path = config_.shaderPath},
        .skybox = {.path = config_.skyboxShaderPath,
                   .vertexEntry = "skyboxVertMain",
                   .fragmentEntry = "skyboxFragMain"},
        .tonemap = {.path = config_.tonemapShaderPath,
                    .fragmentEntry = "tonemapFragMain"},
    };
    const render::ShaderLayouts shaderLayouts =
        render::resolveShaderLayouts(*setLayoutLibrary_, programs);
    const render::LayoutSet& layouts = *shaderLayouts.main;
    if (layouts.bySetIndex.size() < 2) {
        throw std::runtime_error("shader declares no set 1; material sets cannot be built");
    }

    const size_t materialCount = materialRegistry_.size();
    render::PoolBudgetBuilder budget;
    budget.add(layouts.bindingTables[0], render::kMaxFramesInFlight);
    budget.add(layouts.bindingTables[1], materialCount);
    if (shaderLayouts.tonemap) {
        if (shaderLayouts.tonemap->bindingTables.size() <= 3) {
            throw std::runtime_error("tonemap shader declares no set 3");
        }
        budget.add(shaderLayouts.tonemap->bindingTables[3], render::kMaxFramesInFlight);
    }
    descriptorSetAllocator_ = std::make_unique<rhi::DescriptorSetAllocator>(
        vulkanDevice_.device, budget.build());

    for (const auto& material : materialRegistry_.materials()) {
        const auto set = descriptorSetAllocator_->allocate(layouts.bySetIndex[1],
                                                          layouts.bindingTables[1]);
        const std::vector<rhi::DescriptorWrite> values = material->descriptorWrites();
        rhi::DescriptorWriter writer(vulkanDevice_.device, set.set, layouts.bindingTables[1]);
        writer.writeAll(values);
        writer.flush();
        material->attachSet(set.id, set.set);
    }

    // MSAA: honor Config, clamped to device limits; keep the device context
    // and the renderer's runtime settings in agreement with the scene
    // attachments it will create.
    const vk::SampleCountFlagBits chosenMsaa =
        pickMsaaCount(vulkanDevice_.physicalDevice, config_.msaaSamples);
    vulkanDevice_.msaaSamples = chosenMsaa;
    runtime_.settings().display.msaaSamples = chosenMsaa;

    RenderContext rctForRenderer = vulkanDevice_.renderContext();
    render::Renderer::Dependencies deps{
        .rct              = rctForRenderer,
        .alloc            = vmaContext_->getAllocator(),
        .descriptorSets   = *descriptorSetAllocator_,
        .shaders          = *shaderLibrary_,
        .graphicsPool     = *graphicsCommandPool_,
        .cameras          = cameraManager_,
        .settings         = runtime_.settings(),
        .surface          = surface_->handle(),
        .window           = *window_,
        .programs         = std::move(programs),
        .layouts          = shaderLayouts,
        .hdrSampler       = hdrSampler_->getSampler(),
        .factory          = *rhiFactory_,
    };
    renderer_ = std::make_unique<render::Renderer>(std::move(deps));
}

render::FrameInput App::makeFrameInput() const {
    render::FrameInput frameInput{};

    const auto& s = runtime_.settings();
    const auto& sky = scene_.skybox();
    const bool hasEnvironment = sky && sky->environment.valid();
    frameInput.renderFeature = s.renderFeature;
    frameInput.lights = scene_.collectLights();
    frameInput.environment = render::EnvironmentView{
        .texture = hasEnvironment
            ? &resourceRegistry_->texture(sky->environment)
            : &resourceRegistry_->defaultEnvironment(),
        .sampler = environmentSampler_->getSampler(),
    };
    if (s.skybox.visible && hasEnvironment && sky->cubeMesh.valid()) {
        frameInput.skybox = render::SkyboxView{
            .cubeMesh = &resourceRegistry_->mesh(sky->cubeMesh),
            .intensity = s.skybox.intensity,
            .rotationRadians = s.skybox.rotationRadians,
        };
    }
    else if(!s.skybox.visible && hasEnvironment)frameInput.environment.texture = &resourceRegistry_->defaultEnvironment();
    return frameInput;
}

}  // namespace app
