#pragma once
#include "resource/asset/asset_handle.hpp"

namespace scene {

struct Skybox{
    resource::AssetHandle environment{}; // equirectangular 2D, sRGB
};

} // namespace scene