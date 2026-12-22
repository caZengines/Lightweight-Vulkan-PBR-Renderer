#include "render/renderer.hpp"
#include "material/material_pipeline_key.hpp"
#include "platform/log.hpp"
#include "platform/cpu.h"
#include "resource/gpu/texturegpu.hpp"
#include "resource/gpu/shader_library.hpp"


#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <glm/glm.hpp>


#include <vulkan/vulkan_raii.hpp>
#include "rhi/memory/vma_allocator.hpp"
#include "vulkan/vulkan.hpp"

#include "rhi/command/command_pool.hpp"
#include "rhi/present/swapchain.hpp"
#include "rhi/device/render_context.hpp"
#include "rhi/device/rhi_factory.hpp"
#include "render/material/material.hpp"
#include "render/material/material_pipeline_key.hpp"
#include "render/pass/command_recorder.hpp"
#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/frame/frame_resources.hpp"
#include "render/frame/frame_uniforms.hpp"
#include "render/frame/render_target.hpp"
#include "render/frame/frame_input.hpp"
#include "render/pass/pass.hpp"
#include "render/pass/raster_pass.hpp"
#include "render/post_process/post_process_pipeline_spec.hpp"
#include "render/post_process/tonemap_pass.hpp"
#include "render/compute/compute_pass.hpp"
#include "render/compute/compute_resources.hpp"
#include "render/compute/compute_pipeline_library.hpp"
#include "render/compute/compute_pipeline_spec.hpp"
#include "render/pipeline/graphics_pipeline_library.hpp"
#include "render/pipeline/graphics_pipeline.hpp"
#include "render/pipeline/graphics_pipeline_spec.hpp"
#include "render/pipeline/pipeline_layout_library.hpp"
#include "rhi/descriptor/descriptor_write.hpp"
#include "rhi/descriptor/descriptor_writer.hpp"
#include "scene/camera_manager.hpp"

namespace render {

namespace {

// rhi reports the raw surface capabilities; the controller only cares about the
// present-timing subset.
auto toSurfaceSupport(const rhi::SurfaceTimingCapabilities& caps) {
    SurfaceTimingSupport support{};
    support.capabilitiesKnown   = caps.queried;
    support.presentTiming       = caps.presentTimingSupported;
    support.presentAtAbsolute   = caps.presentAtAbsoluteTimeSupport;
    support.presentAtRelative   = caps.presentAtRelativeTimeSupport;
    support.presentStageQueries = caps.presentStageQueries;
    return support;
}

// First stage that consumes the acquired swapchain image.
constexpr vk::PipelineStageFlags kPresentWaitStage =
    vk::PipelineStageFlagBits::eColorAttachmentOutput;

}  // namespace

// ============================================================
// ----------------- PresentTimingController ------------------
// ============================================================

void Renderer::PresentTimingController::setSurfaceSupport(SurfaceTimingSupport support) noexcept {
    support_ = support;

    if (support_.presentStageQueries & vk::PresentStageFlagBitsEXT::eImageFirstPixelVisible) {
        presentStage_ = vk::PresentStageFlagBitsEXT::eImageFirstPixelVisible;
    } else if (support_.presentStageQueries & vk::PresentStageFlagBitsEXT::eImageFirstPixelOut) {
        presentStage_ = vk::PresentStageFlagBitsEXT::eImageFirstPixelOut;
    } else if (support_.presentStageQueries & vk::PresentStageFlagBitsEXT::eRequestDequeued) {
        presentStage_ = vk::PresentStageFlagBitsEXT::eRequestDequeued;
    } else {
        presentStage_ = {};
    }

    auto& log = platform::LogLocator::get();

    if (support_.capabilitiesKnown && !support_.presentTiming) {
        log.write(platform::LogLevel::Warning,
                  "[renderer] This VkSurfaceKHR does not support present timing; frame pacing via "
                  "VK_EXT_present_timing is unavailable");
    } else if (support_.capabilitiesKnown && !support_.presentAtRelative) {
        log.write(platform::LogLevel::Warning,
                  support_.presentAtAbsolute
                      ? "[renderer] The surface supports present timing, but only presentAtAbsoluteTime; "
                        "frame pacing via present-at-relative-time is unavailable (absolute-time "
                        "presentation is not implemented)"
                      : "[renderer] The surface supports present timing queries but neither "
                        "presentAtRelativeTime nor presentAtAbsoluteTime; no present-at-* request will "
                        "take effect");
    } else if (support_.capabilitiesKnown && presentStage_ == vk::PresentStageFlagsEXT{}) {
        log.write(platform::LogLevel::Warning,
                  "[renderer] The surface exposes no display-near present stage (only end-of-queue "
                  "operations); present-stage timestamps are unavailable, so PresentTimingController disable! ");
    }
}

void Renderer::PresentTimingController::queryTimingProperties(vk::Device device, vk::SwapchainKHR swapchain) {
    if(!pfnGetSwapchainTimingProperties_) {
        pfnGetSwapchainTimingProperties_ = reinterpret_cast<PFN_vkGetSwapchainTimingPropertiesEXT>(
            vkGetDeviceProcAddr(device, "vkGetSwapchainTimingPropertiesEXT")
        );
        if(!pfnGetSwapchainTimingProperties_) {
            platform::LogLocator::get().write(platform::LogLevel::Warning, "[renderer] Attempt to obtain 'PFN_vkGetSwapchainTimingPropertiesEXT' pointer failed, so refresh mode remains #UNKNOWN");
            return;
        }
    }
    if(pfnGetSwapchainTimingProperties_) {
        vk::SwapchainTimingPropertiesEXT props{};
        uint64_t counter = 0;
        auto result = pfnGetSwapchainTimingProperties_(device, swapchain, props, &counter);
        if(result != VK_SUCCESS || props.refreshDuration == 0) {
            mode_ = RefreshMode::UNKNOWN;
            platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] Display Refresh Mode: #UNKNOWN");
            return;
        }
        duration_ = props.refreshDuration;
        interval_ = props.refreshInterval;
        if(interval_ == UINT64_MAX) {
            mode_ = RefreshMode::VRR;
            platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] Display Refresh Mode: VRR");
        }
        else if( duration_ == interval_) {
            mode_ = RefreshMode::FRR;
            platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] Display Refresh Mode: FRR");
        }
        else {
            mode_ = RefreshMode::ARR;
            platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] Display Refresh Mode: ARR");
        }
    }
    // The pacer needs present-stage timestamps: vkGetCalibratedTimestampsKHR with
    // a VkSwapchainCalibratedTimestampInfoEXT extension, which is what turns the
    // opaque swapchain time domain into a readable moment.
    if(!pfnGetCalibrated_) {
        pfnGetCalibrated_ = reinterpret_cast<PFN_vkGetCalibratedTimestampsKHR>(
            vkGetDeviceProcAddr(device, "vkGetCalibratedTimestampsKHR")
        );
        if(!pfnGetCalibrated_) {
            platform::LogLocator::get().write(platform::LogLevel::Warning, "[renderer] Attempt to obtain 'PFN_vkGetCalibratedTimestampsKHR' pointer failed; present-stage pacing is unavailable");
        }
    }
}

void Renderer::PresentTimingController::queryTimeDomains(vk::Device device, vk::SwapchainKHR swapchain) {
    pfnGetSwapchainTimeDomainProperties_ = reinterpret_cast<PFN_vkGetSwapchainTimeDomainPropertiesEXT>(
        vkGetDeviceProcAddr(device, "vkGetSwapchainTimeDomainPropertiesEXT")
    );
    if(!pfnGetSwapchainTimeDomainProperties_) {
        mode_ = RefreshMode::UNKNOWN;
        platform::LogLocator::get().write(platform::LogLevel::Warning, "[renderer] Attempt to obtain 'PFN_vkGetSwapchainTimeDomainPropertiesEXT' pointer failed, so refresh mode remains #UNKNOWN");
        return;
    }

    uint64_t count = 0;
    VkSwapchainTimeDomainPropertiesEXT props{};
    props.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_TIME_DOMAIN_PROPERTIES_EXT;
    props.pTimeDomains = nullptr; props.pTimeDomainIds = nullptr;

    VkResult result = pfnGetSwapchainTimeDomainProperties_(device, swapchain, &props, &count);
    if(result != VK_SUCCESS || count == 0) {
        platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] Unsupport any time domain, so refresh mode remains #UNKNOWN");
        mode_ = RefreshMode::UNKNOWN;
        return;
    }
    const uint32_t capacity = props.timeDomainCount;
    timeDomainIds_.resize(capacity);
    timeDomains_.resize(capacity);
    props.timeDomainCount = count;
    props.pTimeDomainIds = timeDomainIds_.data();
    props.pTimeDomains = timeDomains_.data();
    
    std::ignore = pfnGetSwapchainTimeDomainProperties_(device, swapchain, &props, &count);
    selectTimeDomain();
}

void Renderer::PresentTimingController::selectTimeDomain() {
    for(size_t i = 0; i < timeDomains_.size(); ++i) {
        if(timeDomains_[i] == VK_TIME_DOMAIN_PRESENT_STAGE_LOCAL_EXT) {
            timeDomainId_ = timeDomainIds_[i];
            return;
        }
    }
    mode_ = RefreshMode::UNKNOWN;
    platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] could not find suitable time domain, so refresh mode remains #UNKNOWN");
}

std::optional<uint64_t> Renderer::PresentTimingController::samplePresentStageTime(
    vk::Device device, vk::SwapchainKHR swapchain) const {
    if(!pfnGetCalibrated_ || !swapchain) return std::nullopt;
    if(support_.capabilitiesKnown && !support_.presentTiming) return std::nullopt;
    if(timeDomainId_ == 0) return std::nullopt;

    vk::SwapchainCalibratedTimestampInfoEXT swapchainInfo{};
    swapchainInfo.setSwapchain(swapchain)
                 .setPresentStage(presentStage_)
                 .setTimeDomainId(timeDomainId_);

    vk::CalibratedTimestampInfoKHR info{};
    info.setPNext(&swapchainInfo)
        .setTimeDomain(vk::TimeDomainKHR::ePresentStageLocalEXT);

    uint64_t timestamp = 0;
    uint64_t maxDeviation = 0;
    const VkResult result = pfnGetCalibrated_(device, 1, info, &timestamp, &maxDeviation);
    if(result != VK_SUCCESS) return std::nullopt;
    return timestamp;
}

uint64_t Renderer::PresentTimingController::targetDuration(double targetFPS) const {
    if (mode_ == RefreshMode::UNKNOWN || targetFPS <= 0.0 || duration_ == 0) return 0;
    // Without surface support the driver ignores the request entirely.
    if (support_.capabilitiesKnown && !support_.presentTiming) return 0;
    targetPeriod_ = static_cast<uint64_t>(1e9 / targetFPS);
    if(mode_ == RefreshMode::VRR) {
        return computeVRRTargetTime(duration_);
    }
    // Under FRR the request is a per-frame *minimum visible time*, so rounding it
    // to whole refresh cycles silently becomes a rate cap (144 fps on a 300 Hz
    // panel rounds to 3 cycles = 100 fps, and the 2.5/1.5-cycle cases are decided
    // by a +-1 ns difference in the driver-reported refresh duration). The CPU
    // pacer owns the average rate, so hand the raw period to the presentation
    // engine and let it align that to the nearest vblank.
    return targetPeriod_;
}

uint64_t Renderer::PresentTimingController::computeVRRTargetTime(uint64_t duration) const {
    return (targetPeriod_ < duration) ? duration : targetPeriod_;
}

// =================================================================
// ----------------------  renderer  -------------------------------
// =================================================================

Renderer::Renderer(Dependencies deps)
    : window_(deps.window),
      surface_(deps.surface),
      rct_(deps.rct),
      alloc_(deps.alloc),
      cameras_(deps.cameras),
      graphicsPool_(deps.graphicsPool),
      queue_(deps.queue),
      rhiFactory_(deps.factory),
      settings_(deps.settings),
      programs_(std::move(deps.programs)),
      mainLayouts_(deps.layouts.main),
      skyboxLayouts_(deps.layouts.skybox),
      tonemapLayouts_(deps.layouts.tonemap),
      descriptorSets_(deps.descriptorSets),
      shaders_(deps.shaders),
      hdrSampler_(deps.hdrSampler) {
    if (!mainLayouts_) {
        throw std::invalid_argument("Renderer requires a resolved main shader layout");
    }
    if (!tonemapLayouts_ || !programs_.hasTonemap()) {
        throw std::invalid_argument("Renderer requires a resolved tonemap shader layout");
    }
    if (!hdrSampler_) {
        throw std::invalid_argument("Renderer requires a valid HDR sampler");
    }
    pipelineLayouts_ = std::make_unique<PipelineLayoutLibrary>(rct_);

    const rhi::SwapchainSettings swapchainSettings{
        .preferredPresentMode = settings_.display.preferredPresentMode};
    swapchain_ = std::make_unique<rhi::Swapchain>(rct_, surface_, window_,
                                                  swapchainSettings);
    createSceneTarget();

    presentController.setSurfaceSupport(toSurfaceSupport(swapchain_->timingCapabilities()));

    presentController.queryTimingProperties(*rct_.device, *swapchain_->swapChain());
    presentController.queryTimeDomains(*rct_.device, *swapchain_->swapChain());
    frames_ = std::make_unique<FrameResources>();
    frames_->init(rct_.device,
                  graphicsPool_,
                  deps.alloc,
                  descriptorSets_,
                  mainLayouts_->bySetIndex[0],
                  mainLayouts_->bindingTables[0],
                  static_cast<uint32_t>(swapchain_->Image_.images.size()));
    createPipelines();
}

Renderer::~Renderer() {
    if (!cleaned_) cleanup();
}

void Renderer::createPipelines() {
    const std::string_view materialPath = programs_.material.path;
    const std::string_view computePath = programs_.compute.path;

    std::vector<PushConstantRangeSpec> graphicsPushConstants;
    if (const auto& pc = shaders_.pushConstant(materialPath)) {
        graphicsPushConstants.emplace_back(
            PushConstantRangeSpec{pc->stageFlags, pc->offset, pc->size});
    }

    std::vector<PushConstantRangeSpec> computePushConstants;
    if (programs_.hasCompute()) {
        if (mainLayouts_->bySetIndex.size() <= 2 || mainLayouts_->bindingTables.size() <= 2) {
            throw std::runtime_error(
                "compute program requires descriptor set 2 in the main layout");
        }
        if (const auto& pc = shaders_.pushConstant(computePath)) {
            computePushConstants.emplace_back(
                PushConstantRangeSpec{pc->stageFlags, pc->offset, pc->size});
        }
        computeResources_ = std::make_unique<ComputeResources>();
        computeResources_->init(rct_.device, 
                                descriptorSets_, 
                                queue_, 
                                mainLayouts_->bySetIndex[2], 
                                mainLayouts_->bindingTables[2], 
                                kMaxFramesInFlight);
    }

    graphicsLayout_ = &pipelineLayouts_->getFor(mainLayouts_->bySetIndex,
                                                graphicsPushConstants);

    graphicsPipelines_ = std::make_unique<GraphicsPipelineLibrary>(rct_.device, shaders_);
    computePipelines_  = std::make_unique<ComputePipelineLibrary>(rct_.device, shaders_);

    // The skybox shader declares only the global Set 0, so it gets a Set-0-only
    // pipeline layout.
    if (skyboxLayouts_) {
        skyboxLayout_ = &pipelineLayouts_->getFor(skyboxLayouts_->bySetIndex);
    }

    if (programs_.hasCompute()) {
        const PipelineLayout& computeLayout =
            pipelineLayouts_->getFor(mainLayouts_->bySetIndex, computePushConstants);
        ComputePipelineSpec computeSpec{};
        computeSpec.entryPoint = programs_.compute.entry;
        computePipeline_ = &computePipelines_->get(
            computeLayout, computePath, computeSpec);
        platform::LogLocator::get().write(
            platform::LogLevel::Info,
            "[renderer] compute pipeline created: " + std::string(computePath));
    }

    {
        const auto constants = shaders_.specializationConstants(materialPath);
        for(const auto& info : kActiveMaterialUvSlots) {
            const resource::ReflectSpecializationConstant* found = nullptr;
            for(const auto& c : constants) { 
                if(c.id == static_cast<uint32_t>(info.first)) { found = &c; break; }
             }
            if (!found) {
                std::string available;
                for (const auto& c : constants) {
                    if (!available.empty()) available += ", ";
                    available += c.name;
                }
                throw std::runtime_error(
                    "missing specialization constant in " + std::string(materialPath) +
                    "; available: [" + available + "]");
            }
            platform::LogLocator::get().write(
                platform::LogLevel::Info,
                "[renderer] specialization constant id=" + 
                std::to_string(static_cast<uint32_t>(info.first)) + " OK");
        }

        for (const uint32_t id : {static_cast<uint32_t>(MaterialUvSlot::Transform), 6u}) {
            const auto it = std::ranges::find_if(constants, [id](const auto& c) {
                return c.id == id;
            });
            if (it == constants.end()) {
                throw std::runtime_error(
                    "missing specialization constant id=" + std::to_string(id) +
                    " in " + std::string(materialPath));
            }
            platform::LogLocator::get().write(
                platform::LogLevel::Info,
                "[renderer] specialization constant id=" + std::to_string(id) + " OK");
        }
    }
    recorder_ = std::make_unique<CommandRecorder>(rhiFactory_);

    if (tonemapLayouts_->bySetIndex.size() <= 3 ||
        tonemapLayouts_->bindingTables.size() <= 3) {
        throw std::runtime_error(
            "tonemap program requires descriptor set 3 in its layout");
    }
    std::vector<PushConstantRangeSpec> tonemapPushConstants;
    if (const auto& pc = shaders_.pushConstant(programs_.tonemap.path)) {
        tonemapPushConstants.emplace_back(
            PushConstantRangeSpec{pc->stageFlags, pc->offset, pc->size});
    }
    tonemapLayout_ = &pipelineLayouts_->getFor(tonemapLayouts_->bySetIndex,
                                               tonemapPushConstants);

    const std::vector<rhi::DescriptorSetAllocator::AllocatedSet> tonemapSets =
        descriptorSets_.allocate(tonemapLayouts_->bySetIndex[3],
                                 tonemapLayouts_->bindingTables[3],
                                 kMaxFramesInFlight);
    tonemapSetIds_.reserve(tonemapSets.size());
    tonemapSetHandles_.reserve(tonemapSets.size());
    for (const auto& set : tonemapSets) {
        tonemapSetIds_.push_back(set.id);
        tonemapSetHandles_.push_back(set.set);
    }
}

void Renderer::ensureRasterPipelines(const SceneTarget& target) {
    if (rasterVariants_.colorFormat == target.colorFormat &&
        rasterVariants_.depthFormat == target.depthFormat &&
        rasterVariants_.samples     == target.samples) {
        return;
    }
    for (auto& row : rasterVariants_.pipelines) row.fill(nullptr);
    // Skybox and particle pipelines also depend on the target formats/sample
    // count; rebuild them lazily against the new target.
    skyboxPipeline_   = nullptr;
    particlePipeline_ = nullptr;
    rasterVariants_.colorFormat = target.colorFormat;
    rasterVariants_.depthFormat = target.depthFormat;
    rasterVariants_.samples     = target.samples;
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] raster variant cache reset: color=" +
            std::to_string(static_cast<int>(target.colorFormat)) +
            " depth=" + std::to_string(static_cast<int>(target.depthFormat)) +
            " samples=" + std::to_string(static_cast<int>(target.samples)));
}

const GraphicsPipeline* Renderer::skyboxPipelineFor(const SceneTarget& target) {
    if (skyboxPipeline_) return skyboxPipeline_;
    if (!skyboxLayout_ || programs_.skybox.path.empty()) return nullptr;

    GraphicsPipelineSpec spec{};
    spec.colorFormat = target.colorFormat;
    spec.depthFormat = target.depthFormat;
    spec.msaaSamples = target.samples;
    spec.vertexLayout = skyboxVertexLayout();
    spec.topology = vk::PrimitiveTopology::eTriangleList;
    spec.cullMode = vk::CullModeFlagBits::eFront;
    spec.depthTest = true;
    spec.depthWrite = false;
    spec.depthCompareOp = vk::CompareOp::eLessOrEqual;
    spec.blendEnable = false;
    spec.vertEntry = programs_.skybox.vertexEntry;
    spec.fragEntry = programs_.skybox.fragmentEntry;

    skyboxPipeline_ = &graphicsPipelines_->get(*skyboxLayout_, programs_.skybox.path, spec);
    return skyboxPipeline_;
}

const GraphicsPipeline* Renderer::particlePipelineFor(const SceneTarget& target) {
    if (particlePipeline_) return particlePipeline_;
    if (!computePipeline_ || programs_.particles.path.empty()) return nullptr;

    GraphicsPipelineSpec spec{};
    spec.colorFormat = target.colorFormat;
    spec.depthFormat = target.depthFormat;
    spec.msaaSamples = target.samples;
    spec.topology = vk::PrimitiveTopology::eTriangleList;
    spec.cullMode = vk::CullModeFlagBits::eFront;
    spec.depthTest = true;
    spec.depthWrite = false;
    spec.blendEnable = false;
    spec.vertEntry = programs_.particles.vertexEntry;
    spec.fragEntry = programs_.particles.fragmentEntry;
    spec.vertexLayout = {};

    particlePipeline_ = &graphicsPipelines_->get(*graphicsLayout_, programs_.particles.path, spec);
    return particlePipeline_;
}

const GraphicsPipeline* Renderer::rasterPipelineFor(
MaterialPipelineKey key, bool blend, const SceneTarget& target) {
    const uint32_t index = key & (kMaterialPipelineVariantCount - 1u);
    const GraphicsPipeline*& slot = rasterVariants_.pipelines[blend ? 1u : 0u][index];
    if(slot) return slot;

    GraphicsPipelineSpec spec;
    spec.colorFormat = target.colorFormat;
    spec.depthFormat = target.depthFormat;
    spec.msaaSamples = target.samples;
    spec.vertexLayout = meshVertexLayout();
    spec.depthWrite  = !blend;
    spec.blendEnable = blend;
    spec.vertEntry = programs_.material.vertexEntry;
    spec.fragEntry = programs_.material.fragmentEntry;

    spec.SpecializationConstants.reserve(kActiveMaterialUvSlots.size() + 2);
    std::string detail;
    for(size_t i = 0 ; i < kActiveMaterialUvSlots.size() ; ++i) {
        const auto& info = kActiveMaterialUvSlots[i];
        const uint32_t value = uvSetFromKey(key, info.first);
        spec.SpecializationConstants.emplace_back(
            SpecializationConstantValue{static_cast<uint32_t>(info.first), value});
        if (!detail.empty()) detail += ", ";
        detail += std::to_string(static_cast<uint32_t>(info.first)) + "=" + (value ? "1" : "0");
    }
    const uint32_t hasTransform = (key & kTextureTransformBit) ? 1u : 0u; 
    spec.SpecializationConstants.emplace_back(
        SpecializationConstantValue{static_cast<uint32_t>(MaterialUvSlot::Transform), hasTransform});

    const uint32_t hasClearcoat = (key & kClearcoatBit) ? 1u : 0u;
    spec.SpecializationConstants.emplace_back(
        SpecializationConstantValue{6u, hasClearcoat});

    slot = &graphicsPipelines_->get(*graphicsLayout_, programs_.material.path, spec);
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] raster pipeline variant created: key=" + std::to_string(key) +
        " (" + detail + ", cc=" + std::to_string(hasClearcoat) + ") " +
        (blend ? " blend" : " opaque"));
    return slot;
}

const GraphicsPipeline* Renderer::tonemapPipelineFor(vk::Format presentFormat) {
    if (tonemapPipeline_ && tonemapPipelineFormat_ == presentFormat) {
        return tonemapPipeline_;
    }
    if (!tonemapLayout_) return nullptr;

    PostProcessPipelineSpec passSpec{
        .colorFormat = presentFormat,
        .fragmentEntry = programs_.tonemap.fragmentEntry,
    };
    tonemapPipeline_ = &graphicsPipelines_->get(
        *tonemapLayout_, programs_.tonemap.path, passSpec.toGraphicsPipelineSpec());
    tonemapPipelineFormat_ = presentFormat;
    platform::LogLocator::get().write(
        platform::LogLevel::Info,
        "[renderer] tonemap pipeline created: format=" +
            std::to_string(static_cast<int>(presentFormat)));
    return tonemapPipeline_;
}

void Renderer::writeTonemapSet(uint32_t frame, const SceneTarget& scene) {
    assert(frame < tonemapSetHandles_.size());
    assert(tonemapLayouts_ && tonemapLayouts_->bindingTables.size() > 3);

    const vk::ImageView hdrView =
        scene.samples != vk::SampleCountFlagBits::e1 ? scene.resolveView : scene.colorView;

    vk::DescriptorImageInfo hdrInfo;
    hdrInfo.setImageView(hdrView)
           .setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal);
    vk::DescriptorImageInfo samplerInfo;
    samplerInfo.setSampler(hdrSampler_);

    const std::array<vk::DescriptorImageInfo, 1> hdrInfos{hdrInfo};
    const std::array<vk::DescriptorImageInfo, 1> samplerInfos{samplerInfo};
    const std::array<rhi::DescriptorWrite, 2> values{
        rhi::imageWrite("sceneHdr", hdrInfos),
        rhi::imageWrite("sceneHdrSampler", samplerInfos),
    };

    rhi::DescriptorWriter writer(rct_.device,
                                 tonemapSetHandles_[frame],
                                 tonemapLayouts_->bindingTables[3]);
    writer.writeAll(values);
    writer.flush();
}

void Renderer::createSceneTarget() {
    releaseSceneTarget();

    const vk::Extent2D extent = swapchain_->getExtent();
    const vk::Format sceneColorFormat = vk::Format::eR16G16B16A16Sfloat;
    const vk::SampleCountFlagBits samples = settings_.display.msaaSamples;
    const bool useResolve = samples != vk::SampleCountFlagBits::e1;

    vk::ImageUsageFlags colorUsage = vk::ImageUsageFlagBits::eColorAttachment;
    if (useResolve) {
        colorUsage |= vk::ImageUsageFlagBits::eTransientAttachment;
    } else {
        colorUsage |= vk::ImageUsageFlagBits::eSampled;
    }

    vk::ImageCreateInfo colorCI{};
    colorCI.setExtent({extent.width, extent.height, 1})
           .setFormat(sceneColorFormat)
           .setMipLevels(1)
           .setSamples(samples)
           .setTiling(vk::ImageTiling::eOptimal)
           .setUsage(colorUsage)
           .setImageType(vk::ImageType::e2D)
           .setArrayLayers(1);
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    sceneResources_.colorImage.emplace(
        alloc_, static_cast<const VkImageCreateInfo&>(colorCI), allocCI);
    sceneResources_.colorView.emplace(rhiFactory_.createImageView(
        *sceneResources_.colorImage, sceneColorFormat, vk::ImageAspectFlagBits::eColor));

    static constexpr std::array<vk::Format, 3> kDepthCandidates{
        vk::Format::eD32Sfloat, vk::Format::eD32SfloatS8Uint, vk::Format::eD24UnormS8Uint};
    const vk::Format depthFormat = rhiFactory_.findSupportedFormat(
        kDepthCandidates,
        vk::ImageTiling::eOptimal,
        vk::FormatFeatureFlagBits::eDepthStencilAttachment);

    vk::ImageCreateInfo depthCI{};
    depthCI.setExtent({extent.width, extent.height, 1})
           .setFormat(depthFormat)
           .setMipLevels(1)
           .setSamples(samples)
           .setTiling(vk::ImageTiling::eOptimal)
           .setUsage(vk::ImageUsageFlagBits::eDepthStencilAttachment)
           .setImageType(vk::ImageType::e2D)
           .setArrayLayers(1);
    sceneResources_.depthImage.emplace(
        alloc_, static_cast<const VkImageCreateInfo&>(depthCI), allocCI);
    sceneResources_.depthView.emplace(rhiFactory_.createImageView(
        *sceneResources_.depthImage, depthFormat, vk::ImageAspectFlagBits::eDepth));

    if (useResolve) {
        vk::ImageCreateInfo resolveCI{};
        resolveCI.setExtent({extent.width, extent.height, 1})
                 .setFormat(sceneColorFormat)
                 .setMipLevels(1)
                 .setSamples(vk::SampleCountFlagBits::e1)
                 .setTiling(vk::ImageTiling::eOptimal)
                 .setUsage(vk::ImageUsageFlagBits::eColorAttachment |
                           vk::ImageUsageFlagBits::eSampled)
                 .setImageType(vk::ImageType::e2D)
                 .setArrayLayers(1)
                 .setSharingMode(vk::SharingMode::eExclusive)
                 .setInitialLayout(vk::ImageLayout::eUndefined);
        sceneResources_.resolveImage.emplace(
            alloc_, static_cast<const VkImageCreateInfo&>(resolveCI), allocCI);
        sceneResources_.resolveView.emplace(rhiFactory_.createImageView(
            *sceneResources_.resolveImage, sceneColorFormat,
            vk::ImageAspectFlagBits::eColor));
    }

    sceneResources_.colorFormat = sceneColorFormat;
    sceneResources_.depthFormat = depthFormat;
    sceneResources_.samples = samples;
}

void Renderer::releaseSceneTarget() {
    sceneResources_.clear();
}

void Renderer::cleanup() {
    rct_.device.waitIdle();
    for (const rhi::DescriptorSetId id : tonemapSetIds_) {
        if (descriptorSets_.alive(id)) {
            descriptorSets_.release(id);
        }
    }
    tonemapSetIds_.clear();
    tonemapSetHandles_.clear();
    releaseSceneTarget();
    swapchain_->cleanupSwapChain();
    cleaned_ = true;
    // FrameResources members release their own Vulkan handles via RAII after
    // the idle wait above.
    platform::LogLocator::get().write(platform::LogLevel::Info, "[renderer] renderer cleaned");
}

std::optional<Renderer::FrameContext> Renderer::beginFrame(const FrameInput& input) {
    if (!input.environment.valid()) {
        throw std::invalid_argument(
            "Renderer::beginFrame requires a valid FrameInput.environment");
    }

    auto fenceResult =
        rct_.device.waitForFences(*frames_->inFlightFence(frameCursor_), vk::True, UINT64_MAX);
    if (fenceResult != vk::Result::eSuccess) {
        throw std::runtime_error("failed to wait for fence!");
    }

    paceBeforeSubmit();

    auto [result, imageIndex] =
        swapchain_->swapChain().acquireNextImage(UINT64_MAX,
                                                 *frames_->presentComplete(frameCursor_),
                                                 nullptr);
    if (result == vk::Result::eErrorOutOfDateKHR) {
        recreateAfterResize();
        return std::nullopt;  // skip this frame
    }
    if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR) {
        throw std::runtime_error("failed to acquire swap chain image!");
    }

    frameInput_ = input;
    fillUniformBuffer(frameCursor_);
    writeFrameSet(frameCursor_);

    // Only reset the fence when we are actually submitting work.
    rct_.device.resetFences(*frames_->inFlightFence(frameCursor_));
    frames_->commandBuffer(frameCursor_).reset();

    const vk::Extent2D extent = swapchain_->getExtent();
    const SceneTarget sceneTarget{
        .colorImage  = sceneResources_.colorImage->getHandle(),
        .colorView   = *sceneResources_.colorView,
        .resolveImage = sceneResources_.resolveImage
                            ? vk::Image{sceneResources_.resolveImage->getHandle()}
                            : vk::Image{},
        .resolveView = sceneResources_.resolveView
                           ? *sceneResources_.resolveView
                           : vk::ImageView{},
        .depthImage  = sceneResources_.depthImage->getHandle(),
        .depthView   = *sceneResources_.depthView,
        .extent      = extent,
        .colorFormat = sceneResources_.colorFormat,
        .depthFormat = sceneResources_.depthFormat,
        .samples     = sceneResources_.samples,
    };
    const PresentTarget presentTarget{
        .image  = swapchain_->Image_.images[imageIndex],
        .view   = *swapchain_->Image_.views[imageIndex],
        .extent = extent,
        .format = swapchain_->getSurfaceFormat().format,
    };

    return FrameContext{imageIndex, frameCursor_, sceneTarget, presentTarget};
}

void Renderer::record(FrameContext& ctx, std::span<const RenderItem> items) {
    ensureRasterPipelines(ctx.scene);

    vk::raii::CommandBuffer& cmd = frames_->commandBuffer(ctx.frameIndex);
    const vk::DescriptorSet frameSet =
        frames_->descriptorSetHandles()[ctx.frameIndex];
    const PassContext passCtx{cmd, ctx.scene, ctx.present, frameSet};

    recorder_->begin(cmd, ctx.scene, ctx.present);

    if (computePipeline_) {
        computeResources_->recordBarrier(cmd);
        ComputePass computePass{*computePipeline_,
                                ComputeBindings{2, computeResources_->currentSet(ctx.frameIndex)},
                                computeResources_->dispatchSize()};
        computePass.record(passCtx);
        computeResources_->advance();

        rhiFactory_.bufferBarrier(cmd, 
                                  computeResources_->currentReadBuffer(), 
                                  vk::AccessFlagBits2::eShaderWrite, 
                                  vk::AccessFlagBits2::eShaderRead, 
                                  vk::PipelineStageFlagBits2::eComputeShader, 
                                  vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader);
    }

    // The scene emits opaque items first (one per object, possibly several
    // instances) and blend items last (one per instance). Opaque items keep
    // their material-batched order; blend items are re-sorted every frame so
    // the farthest instance is drawn first.
    rasterOpaqueBuckets_.clear();
    rasterBlendBuckets_.clear();
    blendDrawItems_.clear();

    auto addBuckets = [&](std::span<const RenderItem> range, bool blend) {
        size_t begin = 0;
        while (begin < range.size()) {
            const MaterialPipelineKey key = range[begin].material->pipelineKey();
            size_t end = begin + 1;
            while (end < range.size() && range[end].material->pipelineKey() == key) {
                ++end;
            }
            rasterOpaqueBuckets_.emplace_back(RasterBucket{
                rasterPipelineFor(key, blend, ctx.scene),
                range.subspan(begin, end - begin), {}});
            begin = end;
        }
    };
    auto addBlendBuckets = [&](std::span<const RenderItem* const> range) {
        size_t begin = 0;
        while (begin < range.size()) {
            const MaterialPipelineKey key = range[begin]->material->pipelineKey();
            size_t end = begin + 1;
            while (end < range.size() &&
                range[end]->material->pipelineKey() == key) {
                ++end;
            }

            rasterBlendBuckets_.emplace_back(RasterBucket{
                rasterPipelineFor(key, /*blend=*/true, ctx.scene),
                {},
                range.subspan(begin, end - begin)     // blendItems
            });
            begin = end;
        }
};

    const auto blendBeginIt = std::ranges::find_if(
        items, [](const RenderItem& item) { return item.material->isBlend(); });
    const size_t blendBegin = static_cast<size_t>(blendBeginIt - items.begin());

    addBuckets(items.subspan(0, blendBegin), /*blend=*/false);

    if (blendBegin < items.size()) {
        blendDrawItems_.clear();
        blendDrawItems_.reserve(items.size() - blendBegin);

        for (size_t i = blendBegin; i < items.size(); ++i) {
            blendDrawItems_.emplace_back(&items[i]);
        }
        const glm::mat4 view = cameras_.active().viewMatrix();
        auto depthOf = [&](const RenderItem* item) {
            return -(view * glm::vec4(item->worldCenter, 1.0f)).z;
        };
        std::ranges::sort(
            blendDrawItems_, [&](const RenderItem* a, const RenderItem* b) {
                const float depthA = depthOf(a);
                const float depthB = depthOf(b);
                if (depthA != depthB) return depthA > depthB; // far -> near

                const uint32_t matA = a->material->id();
                const uint32_t matB = b->material->id();
                if (matA != matB) return matA < matB;

                return a->firstInstance < b->firstInstance;
            });
        addBlendBuckets(std::span<const RenderItem* const>{blendDrawItems_});
    }
    const GraphicsPipeline* particlePipeline = particlePipelineFor(ctx.scene);
    const ParticleDraw particles =
        particlePipeline
            ? ParticleDraw{particlePipeline,
                        computeResources_->currentSet(ctx.frameIndex),
                        computeResources_->particleCount()}
            : ParticleDraw{};
    RasterPassInput input{};
    input.opaqueBuckets = std::span<const RasterBucket>{rasterOpaqueBuckets_};
    input.blendBuckets  = std::span<const RasterBucket>{rasterBlendBuckets_};
    if (frameInput_.skybox && frameInput_.skybox->valid()) {
        if (const GraphicsPipeline* skyboxPipeline = skyboxPipelineFor(ctx.scene)) {
            input.skybox = SkyboxDraw{skyboxPipeline, frameInput_.skybox->cubeMesh};
        }
    }
    input.particles = particles;
    RasterPass rasterPass{input};
    rasterPass.record(passCtx);

    recorder_->prepareSceneForSampling(cmd, ctx.scene);
    writeTonemapSet(ctx.frameIndex, ctx.scene);
    if (const GraphicsPipeline* tonemapPipeline =
            tonemapPipelineFor(ctx.present.format)) {
        TonemapPassInput tonemapInput{
            .pipeline = tonemapPipeline,
            .hdrSet = tonemapSetHandles_[ctx.frameIndex],
            .exposure = settings_.exposure,
        };
        TonemapPass tonemapPass{tonemapInput};
        tonemapPass.record(passCtx);
    }

    recorder_->end(cmd, ctx.present);
}
// Pacing contract for one frame:
//   - paceBeforeSubmit() owns the *average* cadence. It spaces submissions by
//     1/targetFPS and accumulates the deadline so sleep overshoot does not leak
//     into a lower average rate; a frame that is already late re-syncs instead of
//     trying to catch up.
//   - presentController.targetDuration() only tells the presentation engine when
//     an image may become visible (VkPresentTimingsInfoEXT), so it must stay the
//     raw period: any snapping to whole refresh cycles turns into a rate cap.
void Renderer::resetCpuPacer() noexcept {
    cpuPacerPrimed_ = false;
    lastSubmit_ = {};
}
void Renderer::paceBeforeSubmit() {
    using Clock = platform::SteadyClock;

    const double targetFPS = settings_.display.targetFPS;
    if (!std::isfinite(targetFPS) || targetFPS <= 0.0 ||
        targetFPS > 1'000'000.0) {
        resetCpuPacer();
        return;
    }
    const auto period = std::chrono::round<Clock::duration>(
        std::chrono::duration<double>(1.0 / targetFPS)
    );
    if(period <= Clock::duration::zero()) {
        resetCpuPacer();
        return;
    }

    auto now = Clock::now();
    if(!cpuPacerPrimed_) {
        cpuPacerPrimed_ = true;
        lastSubmit_ = now;
        return;
    }

    const auto deadline = lastSubmit_ + period;
    if (deadline <= now) {
        lastSubmit_ = now;
        return;
    }
    platform::sleepUntil(deadline);
    while(Clock::now() < deadline) platform::relax();

    lastSubmit_ = deadline;
}

void Renderer::endFrame(const FrameContext& ctx) {
    const uint64_t signalValue = frames_->nextSignalValue();
    std::array<vk::Semaphore, 2> signalSemaphores{
        *frames_->renderTimeline(),
        *frames_->presentWait(ctx.imageIndex)};
    std::array<uint64_t, 2> signalValues{signalValue, 0};

    vk::TimelineSemaphoreSubmitInfo timelineSubmitInfo;
    timelineSubmitInfo.setSignalSemaphoreValueCount(2)
                      .setPSignalSemaphoreValues(signalValues.data());

    const vk::SubmitInfo submitInfo = [&] {
        vk::SubmitInfo info;
        info.setWaitSemaphores(*frames_->presentComplete(ctx.frameIndex))
            .setWaitDstStageMask(kPresentWaitStage)
            .setCommandBuffers(*frames_->commandBuffer(ctx.frameIndex))
            .setSignalSemaphores(signalSemaphores)
            .setPNext(&timelineSubmitInfo);
        return info;
    }();

    graphicsPool_.queue().submit(submitInfo, *frames_->inFlightFence(ctx.frameIndex));

    vk::PresentInfoKHR presentInfoKHR{};
    presentInfoKHR.setWaitSemaphores(*frames_->presentWait(ctx.imageIndex))
                  .setSwapchains(*swapchain_->swapChain())
                  .setImageIndices(ctx.imageIndex);

    vk::PresentTimingInfoEXT  timingInfo{};
    vk::PresentTimingsInfoEXT timingsInfo{};
    const auto& support = presentController.surfaceSupport();
    const uint64_t targetDuration = presentController.targetDuration(settings_.display.targetFPS);

    if (targetDuration != 0 && support.presentAtRelative) {
        timingInfo.setFlags(vk::PresentTimingInfoFlagBitsEXT::ePresentAtRelativeTime |
                            vk::PresentTimingInfoFlagBitsEXT::ePresentAtNearestRefreshCycle)
                  .setTargetTime(targetDuration)
                  .setTimeDomainId(presentController.timeDomainId())
                  .setTargetTimeDomainPresentStage(presentController.presentStage());
        timingsInfo.setSwapchainCount(1).setPTimingInfos(&timingInfo);
        presentInfoKHR.setPNext(&timingsInfo);
    }
    auto result = graphicsPool_.queue().presentKHR(presentInfoKHR);
    if (result == vk::Result::eErrorOutOfDateKHR || result == vk::Result::eSuboptimalKHR ||
        framebufferResized) {
        framebufferResized = false;
        recreateAfterResize();
        return;
    }
    else assert(result == vk::Result::eSuccess);

    frameCursor_ = (frameCursor_ + 1) % kMaxFramesInFlight;
}

void Renderer::recreateAfterResize() {
    rct_.device.waitIdle();
    frameCursor_   = 0;
    releaseSceneTarget();
    swapchain_->recreateSwapChain(surface_, window_);
    createSceneTarget();
    // Surface support is a property of the surface, not of the swapchain, but
    // recreateSwapChain re-queried it against the current window system state.
    presentController.setSurfaceSupport(toSurfaceSupport(swapchain_->timingCapabilities()));
    presentController.queryTimingProperties(*rct_.device, *swapchain_->swapChain());
    presentController.queryTimeDomains(*rct_.device, *swapchain_->swapChain());
    frames_->recreateSync(static_cast<uint32_t>(swapchain_->Image_.images.size()));
}

void Renderer::fillUniformBuffer(uint32_t frame) {
    const scene::Camera& camera = cameras_.active();
    UniformBufferObject ubo{};
    ubo.view = camera.viewMatrix();
    ubo.proj = camera.projectionMatrix(
        static_cast<float>(swapchain_->getExtent().width) /
        static_cast<float>(swapchain_->getExtent().height));
    ubo.proj[1][1] *= -1;

    ubo.camPos = glm::vec4(camera.position(), 1.0f);
    ubo.light  = settings_.lighting;
    ubo.feaureMask = frameInput_.renderFeature;

    std::memcpy(frames_->uniformBuffer(frame).mappedData(), &ubo, sizeof(ubo));
}

void Renderer::writeFrameSet(uint32_t frame) {
    vk::DescriptorBufferInfo bufferInfo{};
    bufferInfo.setBuffer(frames_->uniformBuffer(frame).getHandle())
              .setOffset(0)
              .setRange(sizeof(UniformBufferObject));
    vk::DescriptorImageInfo environmentInfo{};
    environmentInfo.setImageLayout(vk::ImageLayout::eShaderReadOnlyOptimal)
                   .setImageView(frameInput_.environment.texture->view());
    vk::DescriptorImageInfo samplerInfo{};
    samplerInfo.setSampler(frameInput_.environment.sampler);

    std::array<vk::WriteDescriptorSet, 3> writes{};
    writes[0].setDstSet(frames_->descriptorSetHandles()[frame])
             .setDstBinding(0)
             .setDescriptorType(vk::DescriptorType::eUniformBuffer)
             .setBufferInfo(bufferInfo);
    writes[1].setDstSet(frames_->descriptorSetHandles()[frame])
             .setDstBinding(1)
             .setDescriptorType(vk::DescriptorType::eSampledImage)
             .setImageInfo(environmentInfo);
    writes[2].setDstSet(frames_->descriptorSetHandles()[frame])
             .setDstBinding(2)
             .setDescriptorType(vk::DescriptorType::eSampler)
             .setImageInfo(samplerInfo);
    rct_.device.updateDescriptorSets(writes, {});
}

void Renderer::SceneResources::clear() noexcept {
    colorView.reset();
    resolveView.reset();
    depthView.reset();
    
    colorImage.reset();
    resolveImage.reset();
    depthImage.reset();

    colorFormat = vk::Format::eUndefined;
    depthFormat = vk::Format::eUndefined;
    samples = vk::SampleCountFlagBits::e1;
}

}  // namespace render
