#include "app/app.hpp"

#include "app/action_context.hpp"
#include "render/compute/panorama.hpp"
#include "app/game_loop.hpp"
#include "platform/window.hpp"
#include "platform/input.hpp"
#include "platform/log.hpp"
#include "render/frame/frame_input.hpp"
#include "rhi/command/command_pool.hpp"
#include "rhi/device/render_context.hpp"
#include "rhi/device/debug_messenger.hpp"
#include "rhi/device/rhi_factory.hpp"
#include "resource/gpu/sampler.hpp"
#include "resource/gpu/upload_queue.hpp"
#include "resource/asset/asset_registry.hpp"
#include "resource/asset/resource_registry.hpp"
#include "resource/gpu/shader_library.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/renderer/renderer.hpp"
#include "render/renderer/renderer_descriptors.hpp"
#include "render/renderer/scene_attachments.hpp"
#include "render/shader_layouts.hpp"
#include "render/shader_programs.hpp"
#include "scene/skybox.hpp"
#include "ui/imgui_overlay.hpp"

#include "vulkan/vulkan.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>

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
    // Drain submitted work before the overlay, scene, and window release resources.
    renderer_.reset();
    imgui_.reset();
    if (scene_.isValid()) {
        platform::LogLocator::get().write(platform::LogLevel::Info, "[App] scene start clean");
        scene_.clear();
    }
    input_.detach(*window_);
    surface_ = nullptr;
    window_.reset();   // destroys the GLFW window and terminates GLFW
    fileLog.flush();
    // The file log is a member of App; the exception handler in main runs after
    // ~App has returned, so detach the locator before it becomes dangling.
    platform::LogLocator::provide(nullptr);
}

void App::run() {
    GameLoop loop(*window_, input_);
    loop.setUpdate([this](float deltaTime) {
        const InputGate gate{.keyboard = !imgui_->capturesKeyboard(), .mouse = !imgui_->capturesMouse()};
        actions_.update(input_, gate);
        runtime_.update(actions_, deltaTime);
        cameraController_.update(actions_, input_, deltaTime, gate);
    });
    loop.setFrame([this] {
        if (!framebuffer_.width || !framebuffer_.height) {
            if (!window_->shouldClose()) window_->waitEvents();
            return false;
        }
        if (const auto extent = renderer_->beginFrame(framebuffer_, runtime_.settings().display)) {
            const auto input = makeFrameInput(*extent);
            const auto items = scene_.collectRenderItems();
            auto& camera = cameraManager_.active();
            ui::PanelStats stats{
                .items = static_cast<uint32_t>(items.size()),
                .lights = static_cast<uint32_t>(input.lights.size()),
                .extent = *extent,
                .orthographic = camera.projection() == scene::Projection::Orthographic,
            };
            imgui_->build(runtime_.settings(), stats);
            camera.setProjection(stats.orthographic ? scene::Projection::Orthographic
                                                     : scene::Projection::Perspective);
            renderer_->renderFrame(input, items);
            return true;
        }
        return false;
    });
    loop.run();
}

void App::initWindow() {
    platform::WindowConfig windowConfig;
    windowConfig.width     = config_.width;
    windowConfig.height    = config_.height;
    windowConfig.title     = config_.title.c_str();
    windowConfig.resizable = config_.resizable;
    window_ = std::make_unique<platform::Window>(windowConfig);
    cameraController_.setWindow(*window_);   // title feedback for camera hotkeys

    framebuffer_ = vk::Extent2D{window_->framebufferWidth(), window_->framebufferHeight()};
    window_->onFramebufferResize = [this](uint32_t width, uint32_t height) {
        framebuffer_ = vk::Extent2D{width, height};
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
    surface_ = vk::raii::SurfaceKHR(vulkanDevice_.instance,
                                    window_->createSurface(*vulkanDevice_.instance));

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
    const auto& sky = scene_.skybox();
    const auto& environment = sky && sky->environment.valid()
        ? resourceRegistry_->texture(sky->environment)
        : resourceRegistry_->defaultEnvironment();
    iblMaps_ = render::bakeIbl(rct, *rhiFactory_, *resourceRegistry_, *shaderLibrary_,
                               *setLayoutLibrary_, config_.iblShaderPath,
                               environment, environmentSampler_->getSampler());
    platform::LogLocator::get().write(platform::LogLevel::Info,
        "[IBL] baked irradiance, prefiltered cube (" +
        std::to_string(iblMaps_.prefiltered->mipLevels()) + " levels) and BRDF LUT");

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
    rendererDescriptors_ = std::make_unique<render::RendererDescriptors>(
        rct.device, shaderLayouts, materialRegistry_, hdrSampler_->getSampler());

    runtime_.settings().display.msaaSamples =
        render::chooseSceneSamples(rct.physicalDevice, config_.msaaSamples);
    runtime_.settings().skybox.intensity = config_.skyboxIntensity;
    runtime_.settings().skybox.rotationRadians = glm::radians(config_.skyboxRotationDegrees);

    imgui_ = std::make_unique<ui::ImGuiOverlay>(
        *window_, vulkanDevice_, graphicsCommandPool_->queue(), *assetRegistry_, *resourceRegistry_,
        resource::readSpirv(config_.uiShaderPath), runtime_.settings());
    render::Renderer::Dependencies deps{
        .context = rct,
        .alloc = vmaContext_->getAllocator(),
        .descriptors = *rendererDescriptors_,
        .shaders = *shaderLibrary_,
        .graphicsPool = *graphicsCommandPool_,
        .surface = surface_,
        .programs = std::move(programs),
        .factory = *rhiFactory_,
        .overlay = imgui_.get(),
    };
    renderer_ = std::make_unique<render::Renderer>(std::move(deps));
}

render::FrameInput App::makeFrameInput(vk::Extent2D extent) const {
    render::FrameInput frameInput{};

    const auto& s = runtime_.settings();
    const auto& sky = scene_.skybox();
    const bool hasEnvironment = sky && sky->environment.valid();
    const auto& camera = cameraManager_.active();
    frameInput.camera = {
        .view = camera.viewMatrix(),
        .projection = camera.projectionMatrix(static_cast<float>(extent.width) / extent.height),
        .position = camera.position(),
    };
    frameInput.exposure = s.exposure;
    frameInput.renderFeature = s.renderFeature;
    frameInput.debugView = s.debugView;
    frameInput.environmentIntensity = s.skybox.intensity;
    frameInput.environmentRotation = s.skybox.rotationRadians;
    frameInput.lights = scene_.collectLights();
    frameInput.environment = render::EnvironmentView{
        .texture = hasEnvironment
            ? resourceRegistry_->texture(sky->environment).view()
            : resourceRegistry_->defaultEnvironment().view(),
        .sampler = environmentSampler_->getSampler(),
        .irradiance = iblMaps_.irradiance->view(),
        .prefiltered = iblMaps_.prefiltered->view(),
        .brdfLut = iblMaps_.brdfLut->view(),
    };
    if (s.skybox.visible && s.debugView == render::DebugView::shaded &&
        hasEnvironment && sky->cubeMesh.valid()) {
        frameInput.skybox = render::SkyboxView{
            .cubeMesh = &resourceRegistry_->mesh(sky->cubeMesh),
        };
    }
    return frameInput;
}

}  // namespace app
