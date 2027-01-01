# Vulkan 渲染器工作指南

目标是实时光栅渲染与离线路径追踪。实现以 `src/` 为准，进度、待办和设计文档索引见 [TUDO.md](TUDO.md)。

## 架构

```text
app       组装引擎、主循环、输入与示例
 ↓
scene     对象、相机、灯光 → RenderItem / FrameInput
ui        与 scene 同层，持有 ImGui 上下文、后端和字体资源，允许持有 Vulkan 对象
 ↓
render    Renderer 编排帧、Pass、管线与描述符
 ↓
resource  资产导入、注册、上传与 Shader 反射
 ↓
platform  窗口、输入、日志、路径与计时
 ↓
rhi       Vulkan 设备、交换链、VMA、命令与同步
```

依赖只向下，跨层通过契约类型通信。修改渲染录制路径前先读 [Skybox 方案](docs/skybox-runtime-plan.md) §11 的 ImGui 约束。

## UI 风格

采用 [GitHub Dark Default](https://primer.style/product/getting-started/react/theme-reference/) 配色。主题集中在 [applyGitHubDark](src/ui/imgui_overlay.cpp)，新面板优先复用 ImGui 样式色。深灰蓝底色搭配浅灰文字，普通控件用灰阶区分交互状态，蓝色只用于勾选、焦点和活动提示。保留统一间距，面板内边距 16、控件间距 8、按钮内边距 8×4，随 DPI 缩放。

## 构建与验证

在仓库根目录执行。新增、移动或重命名 `src/` 文件后必须重新配置，Slang → SPIR-V 由 CMake 管理，禁止手工生成。

```powershell
cmake -S . -B cmake-build-Debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-Debug
.\scripts\validate.ps1
```

- 每次改动都要验证。Debug 与 Release 共用 `bin/main.exe`，确认运行的是 Debug。手动运行时工作目录必须为 `bin/`，使用构建复制的 UCRT64 DLL。
- 脚本启用同步验证，运行 10 秒后用 `CloseMainWindow()` 触发析构。必须得到 `CLEAN-EXIT code=0`，且 `logs/engine.log`、`bin/out.txt`、`bin/err.txt` 无验证警告、同步冲突、引擎错误或 VMA 断言。日志每次启动覆盖。
- 修改场景附件、MSAA resolve 或相关屏障时验证 1x 和 4x（设备支持时），恢复原配置后重新构建。

## 硬性规则

- C++20、Core Guidelines、RAII。优先用指定初始化、`std::span`、`std::string_view`、`[[nodiscard]]`。固定宽度整数不加 `std::`。传递 vulkan-hpp RAII 对象时保留包装。
- 命名空间按层，不加子命名空间。include 从 `src/` 根写全路径，不加子目录搜索路径。不改 `src/extern/`。仅允许 `platform::LogLocator` 作为服务定位器，其余依赖通过构造注入。
- GLFW 限于 platform，scene 头文件禁止 Vulkan/GLFW。resource 不碰描述符，render 不读盘。App 成员按依赖顺序声明，保证 GPU 资源先于其属主和分配器析构。
- Window 注册回调后才初始化 ImGui 平台后端。render 只依赖 `UiOverlay` 契约，在色调映射后录制。ImGui Vulkan 后端自管的原生描述符池和集合是第三方例外，等待 GPU 空闲后通过 `ImGui_ImplVulkan_Shutdown` 释放，随后再销毁平台后端和窗口。
- Set 0 手工布局、按编号写。其余 set 按反射名用 `DescriptorWriter::writeAll()` 和 `flush()`。新增绑定时核对 `App::initRender` 创建的 [RendererDescriptors](src/render/renderer/renderer_descriptors.cpp) 里的池预算。仅 `DescriptorSetAllocator` 持有 RAII 描述符集，所有引用它的提交完成后才能释放。
- 等待 slot fence 后才能复用该槽资源。共享附件跨帧访问、compute → graphics 等依赖必须显式同步。
- 注释用英文，只写当前职责、契约和必要的设计原因。头文件写所有权与生命周期，源文件写局部不变量和 Vulkan 前置条件，不写修改历史。
- 非交互提交用 `git -c commit.gpgsign=false commit`，事后补签。
