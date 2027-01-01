#pragma once

#include "render/pass/pass.hpp"

namespace render {

// App-owned. Renderer calls resetTarget for each new swapchain before UI build
// and records inside a single-sample color-only rendering scope.
class UiOverlay {
public:
    virtual ~UiOverlay() = default;
    virtual void resetTarget(vk::Format format, uint32_t imageCount) = 0;
    [[nodiscard]] virtual bool hasContent() const noexcept = 0;
    virtual void record(const PassContext& ctx) const = 0;
};

} // namespace render
