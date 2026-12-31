#pragma once
#include "resource/data/pixel_format.hpp"
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace resource {

// Tightly packed CPU pixels. Float data stays full precision until upload.
class ImageData {
    public:
        using PixelBuffer = std::variant<
            std::monostate,
            std::vector<uint8_t>,
            std::vector<uint16_t>,
            std::vector<float>
        >;

        ImageData() = default;
        ImageData(std::vector<uint8_t>  p, uint32_t w, uint32_t h)
            : pixels_(std::move(p)), width_(w), height_(h) {
            if (std::get<std::vector<uint8_t>>(pixels_).empty())
                throw std::invalid_argument("ImageData: pixel buffer must not be empty");
        }
        ImageData(std::vector<uint16_t> p, uint32_t w, uint32_t h)
            : pixels_(std::move(p)), width_(w), height_(h) {}
        ImageData(std::vector<float>    p, uint32_t w, uint32_t h)
            : pixels_(std::move(p)), width_(w), height_(h) {}

        bool empty() const;
        PixelFormat format() const;
        std::span<const std::byte> bytes() const;
        size_t byteSize() const;
        // Typed accessor
        template <class T>
        const std::vector<T>& pixels() const {
            return std::get<std::vector<T>>(pixels_);
        }
        //Visitor
        template<class Visitor>
        decltype(auto) visit(Visitor&& v) const {
            return std::visit(std::forward<Visitor>(v), pixels_);
        }

        uint32_t width()  const { return width_; }
        uint32_t height() const { return height_; }

    private:
        PixelBuffer          pixels_;
        uint32_t             width_  = 0;
        uint32_t             height_ = 0;
};

}  // namespace resource
