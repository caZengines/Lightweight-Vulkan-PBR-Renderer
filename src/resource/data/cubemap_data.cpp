#include "resource/data/cubemap_data.hpp"
#include <stdexcept>

namespace resource {

std::vector<std::byte> CubemapData::flatten() const {
    std::vector<std::byte> pixels;
    pixels.reserve(static_cast<size_t>(width_) * height_
                   * bytesPerPixel(format_) * kFaceCount);
    for (const ImageData& face : faces_) {
        const auto bytes = face.bytes();      // span<const std::byte>
        pixels.insert(pixels.end(), bytes.begin(), bytes.end());
    }
    return pixels;
}

void CubemapData::validate() {
    const PixelFormat fmt = faces_[0].format();
    if (fmt == PixelFormat::UNKNOWN || faces_[0].empty()) {
        throw std::invalid_argument(
            "CubemapData: faces must be valid (non-UNKNOWN, non-empty)");
    }
    width_  = faces_[0].width();
    height_ = faces_[0].height();
    if (width_ == 0 || height_ == 0 || width_ != height_) {
        throw std::invalid_argument("CubemapData: cube faces must be square");
    }
    const size_t expectedBytes =
        static_cast<size_t>(width_) * height_ * bytesPerPixel(fmt);
    for (const ImageData& face : faces_) {
        if (face.format() != fmt) {
            throw std::invalid_argument(
                "CubemapData: all faces must have the same pixel format");
        }
        if (face.width() != width_ || face.height() != height_) {
            throw std::invalid_argument(
                "CubemapData: all faces must have identical dimensions");
        }
        if (face.byteSize() != expectedBytes) {
            throw std::invalid_argument(
                "CubemapData: face byte size does not match its format");
        }
    }
    format_ = fmt;
}

} // namespace resource