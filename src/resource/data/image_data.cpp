#include "resource/data/image_data.hpp"
#include "resource/data/pixel_format.hpp"
#include <type_traits>
namespace resource {

bool ImageData::empty() const {
    return std::visit([](const auto& v) -> bool {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::monostate>) return true;
        else return v.empty();
    }, pixels_);
}

PixelFormat ImageData::format() const {
    return std::visit([](const auto& v) ->PixelFormat{
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::monostate>)       return PixelFormat::UNKNOWN;
        else if constexpr (std::is_same_v<T, std::vector<uint8_t>>)  return PixelFormat::RGBA8;
        else if constexpr (std::is_same_v<T, std::vector<uint16_t>>) return PixelFormat::RGBA16F;
        else if constexpr (std::is_same_v<T, std::vector<float>>)    return PixelFormat::RGBA32F;
    }, pixels_);
}

std::span<const std::byte> ImageData::bytes() const {
    return std::visit([](const auto& v) -> std::span<const std::byte> {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::monostate>) {
            return {}; 
        } else {
            return {reinterpret_cast<const std::byte*>(v.data()),
                    v.size() * sizeof(typename T::value_type)};
        }
    }, pixels_);
}

size_t ImageData::byteSize() const {
    return bytes().size();
}

} // namespace resource