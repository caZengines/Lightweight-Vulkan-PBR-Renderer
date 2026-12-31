#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace resource {

class CubemapData;
class ImageData;

// stb_image-based CPU importer. Output is ImageData (RGBA8 or RGBA32F) — the GPU
// image/view is created later by ResourceRegistry, so the importer never
// touches Vulkan types.
class TextureImporter {
    public:
        // Load an image file into RGBA8 CPU pixels. Throws on failure.
        static ImageData load(const std::string& path);

        // Decode a Radiance panorama without LDR or gamma conversion.
        static ImageData loadHDR(const std::string& path);

        // Decode an in-memory encoded image (PNG/JPEG/…) into RGBA8 CPU
        // pixels. Throws on failure.
        static ImageData loadFromMemory(const uint8_t* data, size_t byteCount);

        // Load six files as a cubemap in Vulkan face order
        // (+X, -X, +Y, -Y, +Z, -Z). Throws on decode failure or when face
        // dimensions are not identical squares.
        static CubemapData loadCubemap(const std::array<std::string, 6>& facePaths);
};

}  // namespace resource
