#pragma once

#include "resource/data/image_data.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace resource {

// CPU-side cubemap: six faces in Vulkan order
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

        // Layer-major pixels: face 0, then face 1, ...
        [[nodiscard]] std::vector<std::byte> flatten() const;

    private:
        void validate();

        PixelFormat                       format_{PixelFormat::UNKNOWN};
        std::array<ImageData, kFaceCount> faces_{};
        uint32_t width_{0};
        uint32_t height_{0};
};

} // namespace resource
