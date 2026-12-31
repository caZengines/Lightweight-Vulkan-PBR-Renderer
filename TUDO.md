# Vulkan 渲染器当前状态与待办

## 已实现

- 分层架构、输入语义动作、glTF PBR 材质、实例绘制、透明排序、图形与计算管线、present timing 限帧。
- 手工 Set 0、反射 Set 1+、描述符池预算与表驱动写入。Slang 模块依赖通过 depfile 跟踪。
- Cubemap 加载与默认黑色环境、Skybox 绘制和可见性切换、运行时设置、HDR 场景附件、MSAA resolve 与 Tone Mapping。
- `Config::hdrEnvironmentPath` 指定 2:1 Radiance HDR 经纬图，留空使用六面 LDR。CPU 以 RGBA32F 解码，上传前打包为 RGBA16F。首次加载用 [Compute Shader](shaders/compute/compute.slang) 生成单层 mip 的 Cubemap，面宽为原图宽度的 1/4。转换和同步见 [panorama.cpp](src/render/compute/panorama.cpp)。
- Forward 多光源支持方向光、点光和矩形面光（2×2 中点积分）。`Scene::collectLights()` 打包前 64 盏启用的灯，每灯 64B。每个帧槽等待 fence 后对比 CPU 副本，仅在非空且变化时写 Set 0 binding 3。布局以 `gpu_light.hpp` 和 `lights.slang` 为准。

## 渲染路线

- [ ] IBL 预计算与 PBR 接入。生成漫反射辐照度图、镜面预过滤环境图和 BRDF LUT，分离背景可见性与环境照明开关。
- [ ] 完善 Skybox 与运行时控制面，接入 ImGui。
- [ ] 多光源暂未计算阴影。见 [光源设计记录](docs/light-system-plan.md)。
- [ ] 在单一 Renderer 下用 ShadingPath 组织 Forward、Deferred 和 Auto。Auto 在进入渲染器前解析，RenderFeature 独立于模式，编辑模式保留用户设置。见 [渲染模式方案](docs/render-mode-plan.md)。
- [ ] 推进可选硬件 RT、Shader 模块化与热重载，最终实现离线路径追踪。见 [长期架构](docs/future-architecture.md)。物理与路径追踪测试保持固定随机种子。

## 工程与已知问题

- [ ] 拆分计算与图形队列。目前环境图转换使用同一队列上的一次性命令缓冲，独立于帧录制。
- [ ] 改善固定刷新率下目标 FPS 不能整除刷新率时的顿挫，研究累计误差与 `vkGetPastPresentationTimingEXT` 反馈。
- [ ] Phase 6 将单一目标拆成 5 个静态库，显式列出源文件，统一 `VULKAN_HPP_*` 宏。
- [ ] Shader 程序超过约 6 个时评估 ShaderId 注册表，当前由 `ShaderPrograms` 显式配置。
- [ ] 将 GPU 描述符集引用从 Material 数据中分离。
- [ ] 自动传播对象变换更新。目前调用 `setTransform()` 后需重新 `setInstances()`，已加入场景的对象还要调用 `Scene::invalidateItems()`，以更新实例矩阵和排序中心。
