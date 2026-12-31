#include "render/shader_layouts.hpp"

#include "render/descriptor/descriptor_set_layout_library.hpp"
#include "render/shader_programs.hpp"

#include <array>
#include <stdexcept>
#include <string_view>

namespace render {

ShaderLayouts resolveShaderLayouts(const DescriptorSetLayoutLibrary& library,
                                   const ShaderPrograms& programs) {
    if (programs.material.path.empty()) {
        throw std::invalid_argument("ShaderPrograms requires a material shader path");
    }

    const std::array<std::string_view, 1> mainPaths{programs.material.path};
    ShaderLayouts result{};
    result.main = &library.layoutSetFor(mainPaths);
    if (programs.hasSkybox()) {
        const std::array<std::string_view, 1> skyboxPaths{programs.skybox.path};
        result.skybox = &library.layoutSetFor(skyboxPaths);
    }
    if (programs.hasTonemap()) {
        const std::array<std::string_view, 1> tonemapPaths{programs.tonemap.path};
        result.tonemap = &library.layoutSetFor(tonemapPaths);
    }
    return result;
}

}  // namespace render
