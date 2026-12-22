#pragma once

#include <cstdint>
#include "render/frame/render_settings.hpp"

namespace app {

class ActionContext;

enum class RuntimeRequest : uint32_t {
    None = 0,
    reloadShaders  = 1u << 0,
    reloadTextures = 1u << 1,
    toggleSkybox     = 1u << 2,
    recreateSwapchain = 1u << 3,
};

enum class RenderFeature : uint32_t {
    None = 0,
    clearcoat = 1u << 0
};
 
class Runtime {
    public:
        void update(ActionContext& actions, float dt);

        [[nodiscard]] render::RuntimeSettings&       settings()       noexcept { return settings_; };
        [[nodiscard]] const render::RuntimeSettings& settings() const noexcept { return settings_; };

        void request(RuntimeRequest r) noexcept;
        // Take and clear at the frame boundary
        [[nodiscard]] RuntimeRequest takeRequests() noexcept;

    private:
        render::RuntimeSettings settings_{};
        RuntimeRequest          requests_ = RuntimeRequest::None;
};

} // namespace app