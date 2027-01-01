#pragma once

#include "render/frame/render_target.hpp"

namespace rhi {
class RhiFactory;
}  // namespace rhi

namespace vk {
namespace raii {
class CommandBuffer;
} // namepsace raii
} // namespace vk

namespace render {

class UiOverlay;
struct PassContext;

// Frame-level command-buffer lifecycle and image layout transitions.
// Depends on rhi::RhiFactory.
class CommandRecorder final {
public:
    explicit CommandRecorder(const rhi::RhiFactory& factory) noexcept;

    void begin(vk::raii::CommandBuffer& cmd,
               const SceneTarget& scene,
               const PresentTarget& present);

    void prepareSceneForSampling(vk::raii::CommandBuffer& cmd, const SceneTarget& scene);
    void drawOverlay(const PassContext& ctx, const UiOverlay& overlay);

    void end(vk::raii::CommandBuffer& cmd, const PresentTarget& present);

private:
    const rhi::RhiFactory& factory_;
};

}  // namespace render
