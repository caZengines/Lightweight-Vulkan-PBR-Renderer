#include "ui/imgui_overlay.hpp"

#include "platform/window.hpp"
#include "render/frame/frame_resources.hpp"
#include "resource/asset/asset_registry.hpp"
#include "rhi/device/vulkan_device.hpp"

#include <imgui.h>
#include <imgui_impl_vulkan.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace ui {

// GitHub Dark Default. Colors are sRGB, decoded by the overlay fragment shader.
static void applyGitHubDark(ImGuiStyle& style) {
    const auto rgb = [](uint32_t hex) -> ImVec4 {
        return ImColor(static_cast<int>(hex >> 16), static_cast<int>((hex >> 8) & 255),
                       static_cast<int>(hex & 255));
    };
    const auto canvas = rgb(0x0d1117);
    const auto surface = rgb(0x161b22);
    const auto control = rgb(0x21262d);
    const auto hover = rgb(0x30363d);
    const auto pressed = rgb(0x484f58);
    const auto muted = rgb(0x8b949e);
    const auto accent = rgb(0x58a6ff);
    const auto selection = rgb(0x1f6feb);
    auto& c = style.Colors;
    c[ImGuiCol_Text] = rgb(0xe6edf3);
    c[ImGuiCol_TextDisabled] = muted;
    c[ImGuiCol_WindowBg] = c[ImGuiCol_ScrollbarBg] = canvas;
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgCollapsed] = surface;
    c[ImGuiCol_TitleBgActive] = c[ImGuiCol_PopupBg] = surface;
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = hover;
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Header] = c[ImGuiCol_Button] = control;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered] = hover;
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_HeaderActive] = c[ImGuiCol_ButtonActive] = pressed;
    c[ImGuiCol_CheckboxSelectedBg] = control;
    c[ImGuiCol_CheckMark] = c[ImGuiCol_NavCursor] = accent;
    c[ImGuiCol_SliderGrab] = rgb(0x6e7681);
    c[ImGuiCol_SliderGrabActive] = c[ImGuiCol_TextSelectedBg] = selection;
    c[ImGuiCol_ScrollbarGrab] = hover;
    c[ImGuiCol_ScrollbarGrabHovered] = pressed;
    c[ImGuiCol_ScrollbarGrabActive] = muted;
    c[ImGuiCol_Tab] = c[ImGuiCol_TabDimmed] = surface;
    c[ImGuiCol_TabSelected] = c[ImGuiCol_TabDimmedSelected] = control;
    c[ImGuiCol_TabHovered] = hover;
    c[ImGuiCol_TabSelectedOverline] = accent;
}

ImGuiOverlay::ImGuiOverlay(platform::Window& window, const rhi::VulkanDevice& device,
                           const vk::raii::Queue& queue, resource::AssetRegistry& assets,
                           const resource::ResourceRegistry& resources, std::vector<uint32_t> fragment,
                           const render::RuntimeSettings& defaults)
    : window_(window), device_(device), queue_(queue), fragment_(std::move(fragment)),
      defaults_(defaults), context_(ImGui::CreateContext(), ImGui::DestroyContext) {
    IMGUI_CHECKVERSION();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    auto& style = ImGui::GetStyle();
    const float scale = std::clamp(window_.contentScale(), 1.0f, 1.3333f);
    style.FontSizeBase = std::round(18.0f * scale);
    style.WindowPadding = {16, 16};
    style.FramePadding = {8, 4};
    style.ItemSpacing = {8, 8};
    style.ItemInnerSpacing = {8, 4};
    style.SeparatorTextPadding = {0, 4};
    style.SeparatorTextBorderSize = 1;
    style.WindowRounding = 6;
    style.PopupRounding = 4;
    style.FrameRounding = 3;
    style.GrabRounding = 2;
    style.ScrollbarSize = 10;
    style.WindowTitleAlign = {0, 0.5f};
    style.ScaleAllSizes(scale);

    applyGitHubDark(style);

    // Fixed-size text lets the engine upload one immutable atlas through its asset path.
    if (const char* root = std::getenv("WINDIR")) {
        const auto font = std::filesystem::path(root) / "Fonts/msyh.ttc";
        if (std::filesystem::exists(font)) {
            static const auto ranges = [] {
                ImFontGlyphRangesBuilder builder;
                builder.AddRanges(ImGui::GetIO().Fonts->GetGlyphRangesChineseSimplifiedCommon());
                builder.AddText("帧曝渲糙");
                ImVector<ImWchar> result;
                builder.BuildRanges(&result);
                return result;
            }();
            ImFontConfig config;
            config.OversampleH = 1;
            chinese_ = io.Fonts->AddFontFromFileTTF(font.string().c_str(), style.FontSizeBase,
                                                    &config, ranges.Data) != nullptr;
        }
    }
    if (!chinese_) {
        ImFontConfig config;
        config.SizePixels = style.FontSizeBase;
        io.Fonts->AddFontDefaultVector(&config);
    }
    uint8_t* pixels = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
    resource::ImageData image(std::vector<uint8_t>(pixels, pixels + w * h * 4), w, h);
    atlas_ = assets.loadImageData("<ui>#atlas", image, {
        .mipLevels = 1, .format = vk::Format::eR8G8B8A8Unorm, .generateMips = false});
    atlasView_ = resources.texture(atlas_).view();
    window_.initImGuiPlatform();
}

ImGuiOverlay::~ImGuiOverlay() {
    shutdownRenderer();
    window_.shutdownImGuiPlatform();
}

void ImGuiOverlay::shutdownRenderer() {
    auto& io = ImGui::GetIO();
    if (!io.BackendRendererUserData) return;
    io.Fonts->SetTexID(ImTextureID_Invalid);
    ImGui_ImplVulkan_Shutdown();
}

void ImGuiOverlay::resetTarget(vk::Format format, uint32_t imageCount) {
    // Recreate the backend buffer ring together with the renderer's slot fences.
    shutdownRenderer();
    if (imageCount < render::kMaxFramesInFlight)
        throw std::runtime_error("ImGui needs one buffer per frame in flight");
    format_ = static_cast<VkFormat>(format);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = *device_.instance;
    info.PhysicalDevice = *device_.physicalDevice;
    info.Device = *device_.device;
    info.QueueFamily = device_.graphicsQueueIndex;
    info.Queue = *queue_;
    info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
    info.MinImageCount = render::kMaxFramesInFlight;
    info.ImageCount = imageCount;
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = 1, .pColorAttachmentFormats = &format_};
    if (format == vk::Format::eB8G8R8A8Srgb || format == vk::Format::eR8G8B8A8Srgb ||
        format == vk::Format::eA8B8G8R8SrgbPack32) {
        info.CustomShaderFragCreateInfo = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = fragment_.size() * sizeof(uint32_t), .pCode = fragment_.data()};
    }
    info.CheckVkResultFn = [](VkResult result) {
        if (result < 0) throw std::runtime_error("ImGui Vulkan error " + std::to_string(result));
    };
    if (!ImGui_ImplVulkan_Init(&info)) throw std::runtime_error("ImGui Vulkan init failed");

    auto& io = ImGui::GetIO();
    io.BackendFlags &= ~ImGuiBackendFlags_RendererHasTextures;
    auto set = ImGui_ImplVulkan_AddTexture(atlasView_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    io.Fonts->SetTexID(reinterpret_cast<ImTextureID>(set));
}

bool ImGuiOverlay::capturesMouse() const noexcept {
    return visible_ && ImGui::GetIO().WantCaptureMouse;
}

bool ImGuiOverlay::capturesKeyboard() const noexcept {
    return visible_ && ImGui::GetIO().WantCaptureKeyboard;
}

void ImGuiOverlay::build(render::RuntimeSettings& settings, PanelStats& stats) {
    ImGui_ImplVulkan_NewFrame();
    window_.beginImGuiFrame();
    ImGui::NewFrame();
    if (ImGui::IsKeyPressed(ImGuiKey_F1, false)) visible_ = !visible_;
    if (visible_) drawPanel(settings, stats);
    ImGui::Render();
    ImGui::GetDrawData()->Textures = nullptr;
}

bool ImGuiOverlay::hasContent() const noexcept {
    const auto* data = ImGui::GetDrawData();
    return data && data->TotalVtxCount > 0;
}

void ImGuiOverlay::record(const render::PassContext& ctx) const {
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), *ctx.cmd);
}

} // namespace ui
