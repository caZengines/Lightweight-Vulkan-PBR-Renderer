#pragma once

#include <chrono>
#include <optional>
#include <vulkan/vulkan.hpp>

namespace rhi { class Swapchain; }

namespace render {

// CPU deadlines and optional presentation timing belong to one swapchain generation.
class FramePacer final {
public:
    void reset(const rhi::Swapchain& swapchain);
    [[nodiscard]] std::optional<vk::PresentTimingInfoEXT> wait(double targetFPS);

private:
    std::optional<std::chrono::steady_clock::time_point> lastDeadline_;
    std::optional<vk::PresentTimingInfoEXT> timing_;
    uint64_t minimumPeriodNs_ = 0;
};

}  // namespace render
