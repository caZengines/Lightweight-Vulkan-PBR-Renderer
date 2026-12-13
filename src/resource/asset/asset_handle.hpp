#pragma once

#include <cstdint>
#include <utility>

namespace resource {

class AssetRegistry;

// ---------------------------------------------------------------------------
// AssetHandle — opaque, refcounted reference to a ResourceRegistry-owned GPU
// asset. A null handle (id == 0) is the Null Object: render code falls back to
// ResourceRegistry's built-in default assets (GPP Service Locator's Null service).
// Copying a handle retains the asset; the last release unloads it from
// ResourceRegistry (refcounting lives in AssetRegistry).
//
// AssetHandle is the CPU-side cross-layer contract: upper layers include this
// header without pulling in GPU-side declarations.
// ---------------------------------------------------------------------------
class AssetHandle {
    public:
        AssetHandle() noexcept = default;
        AssetHandle(const AssetHandle& other);
        AssetHandle& operator=(const AssetHandle& other);
        AssetHandle(AssetHandle&& other) noexcept;
        AssetHandle& operator=(AssetHandle&& other) noexcept;
        ~AssetHandle();
        void swap(AssetHandle& other) noexcept {
            std::swap(registry_, other.registry_);
            std::swap(id_, other.id_);
        }

        uint32_t id() const noexcept { return id_; }
        bool     valid() const noexcept { return id_ != 0; }
        explicit operator bool() const noexcept { return valid(); }
        bool operator==(const AssetHandle&) const noexcept = default;

    private:
        friend class AssetRegistry;
        AssetHandle(AssetRegistry* registry, uint32_t id) noexcept;

        AssetRegistry* registry_ = nullptr;
        uint32_t       id_       = 0;
};

}  // namespace resource
