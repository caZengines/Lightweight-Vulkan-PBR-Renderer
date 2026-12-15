#pragma once
#include "resource/asset/asset_handle.hpp"

namespace scene {

struct Skybox{
    resource::AssetHandle environment{}; // cube environment, sRGB
    resource::AssetHandle cubeMesh{};    // unit cube used as skybox geometry
};

} // namespace scene
