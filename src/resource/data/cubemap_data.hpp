#pragma once

#include "resource/data/image_data.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace resource {

// CPU-side cubemap: six RGBA8 faces in Vulkan order
// (+X, -X, +Y, -Y, +Z, -Z). All faces must be square and have identical
// dimensions. The GPU upload consumes flatten() as layer-major pixels.
class CubemapData {
    public:
        static constexpr size_t kFaceCount = 6;

        CubemapData() = default;

        explicit CubemapData(std::array<ImageData, kFaceCount> faces)
            : faces_(std::move(faces)) {
            validate();
        }

        [[nodiscard]] const std::array<ImageData, kFaceCount>& faces() const noexcept {
            return faces_;
        }
        [[nodiscard]] uint32_t width() const noexcept { return width_; }
        [[nodiscard]] uint32_t height() const noexcept { return height_; }
        [[nodiscard]] bool empty() const noexcept { return width_ == 0 || height_ == 0; }

        // Layer-major RGBA8 pixels: face 0, then face 1, ...
        [[nodiscard]] std::vector<uint8_t> flatten() const {
            std::vector<uint8_t> pixels;
            pixels.reserve(static_cast<size_t>(width_) * height_ * 4 * kFaceCount);
            for (const ImageData& face : faces_) {
                pixels.insert(pixels.end(), face.pixels().begin(), face.pixels().end());
            }
            return pixels;
        }

    private:
        void validate() {
            if (faces_[0].empty()) {
                throw std::invalid_argument("CubemapData: faces must not be empty");
            }
            width_  = faces_[0].width();
            height_ = faces_[0].height();
            if (width_ == 0 || height_ == 0 || width_ != height_) {
                throw std::invalid_argument("CubemapData: cube faces must be square");
            }

            const size_t expectedBytes = static_cast<size_t>(width_) * height_ * 4;
            for (const ImageData& face : faces_) {
                if (face.empty()) {
                    throw std::invalid_argument("CubemapData: all six faces are required");
                }
                if (face.width() != width_ || face.height() != height_) {
                    throw std::invalid_argument(
                        "CubemapData: all faces must have identical dimensions");
                }
                if (face.pixels().size() != expectedBytes) {
                    throw std::invalid_argument(
                        "CubemapData: faces must contain RGBA8 pixels");
                }
            }
        }

        std::array<ImageData, kFaceCount> faces_{};
        uint32_t width_  = 0;
        uint32_t height_ = 0;
};

} // namespace resource
