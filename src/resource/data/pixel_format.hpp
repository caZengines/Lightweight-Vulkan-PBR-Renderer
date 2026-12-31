#pragma once

#include <cstdint>
#include <vulkan/vulkan.hpp>
namespace resource {

enum class PixelFormat : uint8_t {
    RGBA8, RGBA16F, RGBA32F, UNKNOWN
};

template<PixelFormat F> struct PixelTraits;
template<> struct PixelTraits<PixelFormat::RGBA8>   { using type = uint8_t;  };
template<> struct PixelTraits<PixelFormat::RGBA16F> { using type = uint16_t; };
template<> struct PixelTraits<PixelFormat::RGBA32F> { using type = float;    };

// When 0 is returned, it represents unknown format
constexpr size_t bytesPerPixel(PixelFormat f) noexcept {
    switch (f) {
        case PixelFormat::RGBA8:   return 4;
        case PixelFormat::RGBA16F: return 8;
        case PixelFormat::RGBA32F: return 16;
        case PixelFormat::UNKNOWN: return 0;
    }
    return 0;
}

inline VkFormat toVkFormat(PixelFormat f) noexcept {
    switch (f) {
        case PixelFormat::RGBA8: return VK_FORMAT_R8G8B8A8_UNORM;
        case PixelFormat::RGBA16F: return VK_FORMAT_R16G16B16A16_SFLOAT;
        case PixelFormat::RGBA32F: return VK_FORMAT_R32G32B32A32_SFLOAT;
        case PixelFormat::UNKNOWN: return VK_FORMAT_UNDEFINED;
    }
    return VK_FORMAT_UNDEFINED;
}

} // namespace resource