#include "resource/import/texture_importer.hpp"
#include "resource/data/cubemap_data.hpp"
#include "resource/data/image_data.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include "extern/stb_image.h"

#include <cstddef>
#include <stdexcept>
#include <utility>

namespace resource {

ImageData TextureImporter::load(const std::string& path) {
    int texWidth = 0, texHeight = 0, texChannel = 0;
    stbi_uc* pixels = stbi_load(path.c_str(), &texWidth, &texHeight, &texChannel, STBI_rgb_alpha);
    if (!pixels) {
        throw std::runtime_error("failed to load texture image: " + path);
    }
    const size_t byteCount = static_cast<size_t>(texWidth) * static_cast<size_t>(texHeight) * 4;
    std::vector<uint8_t> data(pixels, pixels + byteCount);
    stbi_image_free(pixels);
    return ImageData(std::move(data), static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight));
}

ImageData TextureImporter::loadFromMemory(const uint8_t* data, size_t byteCount) {
    int texWidth = 0, texHeight = 0, texChannel = 0;
    stbi_uc* pixels = stbi_load_from_memory(data, static_cast<int>(byteCount),
                                            &texWidth, &texHeight, &texChannel, STBI_rgb_alpha);
    if (!pixels) {
        throw std::runtime_error("failed to decode embedded texture image (" +
                                 std::to_string(byteCount) + " bytes)");
    }
    const size_t rgbaByteCount = static_cast<size_t>(texWidth) * static_cast<size_t>(texHeight) * 4;
    std::vector<uint8_t> rgba(pixels, pixels + rgbaByteCount);
    stbi_image_free(pixels);
    return ImageData(std::move(rgba), static_cast<uint32_t>(texWidth), static_cast<uint32_t>(texHeight));
}

CubemapData TextureImporter::loadCubemap(const std::array<std::string, 6>& facePaths) {
    std::array<ImageData, CubemapData::kFaceCount> faces;
    for (size_t face = 0; face < faces.size(); ++face) {
        faces[face] = load(facePaths[face]);
    }
    return CubemapData(std::move(faces));
}

}  // namespace resource
