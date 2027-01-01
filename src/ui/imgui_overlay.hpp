#pragma once

#include "render/pass/ui_overlay.hpp"
#include "render/frame/render_settings.hpp"
#include "resource/asset/asset_handle.hpp"
#include <memory>
#include <vector>

struct ImGuiContext;
namespace platform { class Window; }
namespace resource { class ResourceRegistry; }
namespace rhi { class VulkanDevice; }

namespace ui {

struct PanelStats {
    uint32_t items;
    uint32_t lights;
    vk::Extent2D extent;
    bool orthographic;
};

// Owns one ImGui context, both backends and the atlas handle. App must drain
// the graphics queue before destruction and keep all injected owners alive.
class ImGuiOverlay final : public render::UiOverlay {
public:
    ImGuiOverlay(platform::Window& window, const rhi::VulkanDevice& device,
                 const vk::raii::Queue& queue, resource::AssetRegistry& assets,
                 const resource::ResourceRegistry& resources, std::vector<uint32_t> fragment,
                 const render::RuntimeSettings& defaults);
    ~ImGuiOverlay() override;

    void resetTarget(vk::Format format, uint32_t imageCount) override;
    [[nodiscard]] bool hasContent() const noexcept override;
    void record(const render::PassContext& ctx) const override;

    [[nodiscard]] bool capturesMouse() const noexcept;
    [[nodiscard]] bool capturesKeyboard() const noexcept;
    void build(render::RuntimeSettings& settings, PanelStats& stats);

private:
    void drawPanel(render::RuntimeSettings& settings, PanelStats& stats);
    void shutdownRenderer();

    platform::Window& window_;
    const rhi::VulkanDevice& device_;
    const vk::raii::Queue& queue_;
    std::vector<uint32_t> fragment_;
    render::RuntimeSettings defaults_;
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> context_;
    resource::AssetHandle atlas_;
    vk::ImageView atlasView_;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    bool chinese_ = false;
    bool visible_ = true;
};

} // namespace ui
