#include "render/renderer/frame_pacer.hpp"

#include "platform/cpu.h"
#include "platform/log.hpp"
#include "rhi/present/swapchain.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace render {

void FramePacer::reset(const rhi::Swapchain& swapchain) {
    lastDeadline_.reset();
    timing_.reset();
    minimumPeriodNs_ = 0;

    const auto& caps = swapchain.timingCapabilities();
    if (!caps.presentTimingSupported || !caps.presentAtRelativeTimeSupport) return;

    vk::PresentStageFlagsEXT stage{};
    for (const auto candidate : {vk::PresentStageFlagBitsEXT::eImageFirstPixelVisible,
                                 vk::PresentStageFlagBitsEXT::eImageFirstPixelOut,
                                 vk::PresentStageFlagBitsEXT::eRequestDequeued}) {
        if (caps.presentStageQueries & candidate) {
            stage = candidate;
            break;
        }
    }
    if (!stage) return;

    const auto& handle = swapchain.swapChain();
    const auto properties = handle.getTimingPropertiesEXT();
    if (properties.result != vk::Result::eSuccess) return;
    const auto& refresh = properties.value.first;
    if (refresh.refreshDuration == 0) return;

    vk::SwapchainTimeDomainPropertiesEXT domains{};
    uint64_t counter = 0;
    if (handle.getTimeDomainPropertiesEXT(&domains, &counter) != vk::Result::eSuccess ||
        domains.timeDomainCount == 0) return;

    // The change counter is independent of the array capacity in timeDomainCount.
    std::vector<vk::TimeDomainKHR> types(domains.timeDomainCount);
    std::vector<uint64_t> ids(domains.timeDomainCount);
    domains.pTimeDomains = types.data();
    domains.pTimeDomainIds = ids.data();
    if (handle.getTimeDomainPropertiesEXT(&domains, &counter) != vk::Result::eSuccess) return;
    for (uint32_t i = 0; i < domains.timeDomainCount; ++i) {
        if (types[i] != vk::TimeDomainKHR::ePresentStageLocalEXT) continue;
        timing_.emplace()
            .setFlags(vk::PresentTimingInfoFlagBitsEXT::ePresentAtRelativeTime |
                      vk::PresentTimingInfoFlagBitsEXT::ePresentAtNearestRefreshCycle)
            .setTimeDomainId(ids[i])
            .setTargetTimeDomainPresentStage(stage);
        const bool variable = refresh.refreshInterval == UINT64_MAX;
        if (variable) minimumPeriodNs_ = refresh.refreshDuration;
        const auto mode = variable ? "VRR" : (refresh.refreshInterval == refresh.refreshDuration ? "FRR" : "ARR");
        platform::LogLocator::get().write(platform::LogLevel::Info,
            std::string("[renderer] Display Refresh Mode: ") + mode);
        return;
    }
}

std::optional<vk::PresentTimingInfoEXT> FramePacer::wait(double targetFPS) {
    using Clock = platform::SteadyClock;
    if (!std::isfinite(targetFPS) || targetFPS < 1e-6 || targetFPS > 1'000'000.0) {
        lastDeadline_.reset();
        return std::nullopt;
    }
    const auto period = std::chrono::round<Clock::duration>(std::chrono::duration<double>(1.0 / targetFPS));
    const auto now = Clock::now();
    if (lastDeadline_ && *lastDeadline_ + period > now) {
        *lastDeadline_ += period;
        platform::sleepUntil(*lastDeadline_);
        while (Clock::now() < *lastDeadline_) platform::relax();
    } else {
        lastDeadline_ = now;
    }

    // CPU deadlines set the cadence. Rounding the minimum visible period to
    // whole refresh cycles here would cap non-divisor rates below their target.
    if (timing_) timing_->setTargetTime(std::max(minimumPeriodNs_, static_cast<uint64_t>(1e9 / targetFPS)));
    return timing_;
}

}  // namespace render
