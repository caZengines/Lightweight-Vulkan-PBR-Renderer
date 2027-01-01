#include "ui/imgui_overlay.hpp"

#include <imgui.h>
#include <algorithm>
#include <string>

namespace ui {

void ImGuiOverlay::drawPanel(render::RuntimeSettings& s, PanelStats& stats) {
    using F = render::RenderFeature;
    const auto tr = [this](const char* zh, const char* en) { return chinese_ ? zh : en; };
    const auto& io = ImGui::GetIO();
    const float scale = ImGui::GetFontSize() / 18.0f;
    const float width = std::min(366.0f * scale, std::max(240.0f, io.DisplaySize.x - 32));
    ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, std::max(100.0f, io.DisplaySize.y - 32)});
    if (!ImGui::Begin(tr("渲染调试     /     F1 隐藏", "Render inspector     /     F1 to hide"),
                      nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::End();
        return;
    }

    const auto& style = ImGui::GetStyle();
    const float left = ImGui::GetCursorPosX();
    const float available = ImGui::GetContentRegionAvail().x;
    const float gap = style.ItemSpacing.x;
    const float labelWidth = ImGui::CalcTextSize(tr("环境旋转", "Exposure")).x;
    const float controlWidth = available - labelWidth - style.ItemInnerSpacing.x;
    ImGui::Text("%.0f FPS", io.Framerate);
    ImGui::SameLine();
    ImGui::Text("%.2f ms", 1000.0f / std::max(io.Framerate, 1.0f));
    ImGui::SameLine();
    ImGui::TextDisabled("%u x %u  /  %ux", stats.extent.width, stats.extent.height,
                        static_cast<uint32_t>(s.display.msaaSamples));

    const char* views[] = {tr("完整渲染", "Shaded"), tr("底色", "Base color"),
        tr("世界空间法线", "World normals"), tr("金属度", "Metallic"),
        tr("粗糙度", "Roughness"), tr("环境遮蔽", "Occlusion"), tr("自发光", "Emission")};
    int view = static_cast<int>(s.debugView);
    ImGui::SetNextItemWidth(available);
    if (ImGui::Combo("##view", &view, views, IM_COUNTOF(views)))
        s.debugView = static_cast<render::DebugView>(view);
    const bool preview = s.debugView != render::DebugView::shaded;
    if (preview) {
        ImGui::TextDisabled("%s", tr("通道预览已跳过光照和色调映射", "Lighting and tone mapping bypassed"));
    }

    auto feature = [&](const char* label, F flag) {
        ImGui::CheckboxFlags(label, &s.renderFeature, render::bit(flag));
    };
    // Keep checkbox rows on the same vertical rhythm as standalone widgets.
    const auto columnStep = [&](int columns, const char* longestLabel) {
        const float step = (available + gap) / columns;
        const float required = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x
                             + ImGui::CalcTextSize(longestLabel).x + gap;
        return step >= required ? step : 0.0f;
    };

    ImGui::SeparatorText(tr("材质", "Material"));
    const char* metalLabel = tr("金属度 / 粗糙度", "Metal / rough");
    const float materialStep = columnStep(2, metalLabel);
    feature(tr("底色贴图", "Base color"), F::baseColor);
    if (materialStep > 0) ImGui::SameLine(left + materialStep);
    feature(tr("法线贴图", "Normal map"), F::normal);
    feature(metalLabel, F::metallicRoughness);
    if (materialStep > 0) ImGui::SameLine(left + materialStep);
    feature(tr("环境遮蔽", "Occlusion"), F::occlusion);
    feature(tr("自发光", "Emission"), F::emission);
    if (materialStep > 0) ImGui::SameLine(left + materialStep);
    ImGui::BeginDisabled(preview);
    feature(tr("清漆层", "Clearcoat"), F::clearcoat);
    ImGui::SetItemTooltip("%s", tr("小键盘 1  /  仅影响带清漆层的材质", "Num 1  /  Materials with a clearcoat layer"));
    ImGui::EndDisabled();

    ImGui::SeparatorText(tr("光照与环境", "Lighting"));
    ImGui::BeginDisabled(preview);
    const char* skyLabel = tr("天空  F6", "Sky  F6");
    const float lightStep = columnStep(3, skyLabel);
    feature(tr("直接光", "Direct"), F::directLight);
    if (lightStep > 0) ImGui::SameLine(left + lightStep);
    feature("IBL", F::ibl);
    ImGui::SetItemTooltip("%s", tr("环境漫反射与镜面反射", "Diffuse and specular environment lighting"));
    if (lightStep > 0) ImGui::SameLine(left + 2 * lightStep);
    ImGui::Checkbox(skyLabel, &s.skybox.visible);
    ImGui::PushItemWidth(controlWidth);
    ImGui::SliderFloat(tr("曝光", "Exposure"), &s.exposure, 0.05f, 8.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    ImGui::SliderFloat(tr("环境亮度", "Intensity"), &s.skybox.intensity, 0, 5, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderAngle(tr("环境旋转", "Rotation"), &s.skybox.rotationRadians, -180, 180,
                       "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopItemWidth();
    ImGui::EndDisabled();

    if (ImGui::CollapsingHeader(tr("相机与性能", "Camera and performance"))) {
        ImGui::TextDisabled(tr("%u 个绘制项    /    %u 盏灯", "%u render items    /    %u lights"),
                            stats.items, stats.lights);
        ImGui::Checkbox(tr("正交投影    /    小键盘 5", "Orthographic    /    Num 5"), &stats.orthographic);
        ImGui::SetNextItemWidth(controlWidth);
        const int cap = static_cast<int>(s.display.targetFPS);
        const auto label = cap ? std::to_string(cap) : tr("不限制", "Uncapped");
        if (ImGui::BeginCombo(tr("帧率上限", "FPS limit"), label.c_str())) {
            for (int fps : {0, 30, 60, 90, 120, 144, 165, 240}) {
                if (ImGui::Selectable(fps ? std::to_string(fps).c_str() : tr("不限制", "Uncapped"), fps == cap))
                    s.display.targetFPS = fps;
            }
            ImGui::EndCombo();
        }
        ImGui::TextDisabled("%s", tr("中键旋转    Shift + 中键平移", "MMB orbit    Shift + MMB pan"));
        ImGui::TextDisabled("%s", tr("Shift + 右键漫游    WASD / QE", "Shift + RMB fly    WASD / QE"));
    }
    if (ImGui::Button(tr("恢复渲染默认值", "Reset rendering"), {available, 0})) {
        s.renderFeature = defaults_.renderFeature;
        s.debugView = defaults_.debugView;
        s.skybox = defaults_.skybox;
        s.exposure = defaults_.exposure;
        s.display.targetFPS = defaults_.display.targetFPS;
    }
    ImGui::End();
}

} // namespace ui
