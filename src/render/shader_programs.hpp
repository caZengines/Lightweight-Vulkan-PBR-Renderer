#pragma once

#include <string>

namespace render {

// One raster pipeline's SPIR-V module and the entry points it uses. Paths are
// app-resolved (absolute) and must stay readable while the renderer exists.
struct GraphicsProgram {
    std::string path;
    std::string vertexEntry = "vertMain";
    std::string fragmentEntry = "fragMain";
};

// One post-process pass's SPIR-V module and fragment entry point. The vertex
// entry is fixed by the shared fullscreen-triangle source included by every
// post-process shader, so it is not configurable here.
struct PostProcessProgram {
    std::string path;
    std::string fragmentEntry = "fragMain";
};

// The shader programs the renderer knows about. Fields are explicit while the
// count is small; replacing them with a ShaderId registry is deferred until the
// number of modules grows (README TODO).
struct ShaderPrograms {
    GraphicsProgram material;   // forward material pipelines
    GraphicsProgram skybox;     // background cube; empty path disables it
    PostProcessProgram tonemap; // fullscreen HDR to present pass

    [[nodiscard]] bool hasSkybox() const noexcept { return !skybox.path.empty(); }
    [[nodiscard]] bool hasTonemap() const noexcept { return !tonemap.path.empty(); }
};

}  // namespace render
