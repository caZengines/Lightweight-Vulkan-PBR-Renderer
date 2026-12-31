#pragma once

namespace render {

class DescriptorSetLayoutLibrary;
struct LayoutSet;
struct ShaderPrograms;

// Non-owning views of the descriptor layouts resolved for the active shader
// programs. DescriptorSetLayoutLibrary owns the LayoutSets; the library must
// outlive every user of this structure.
struct ShaderLayouts {
    const LayoutSet* main = nullptr;    // forward material
    const LayoutSet* skybox = nullptr;  // Set 0 only; null when no skybox program
    const LayoutSet* tonemap = nullptr; // post-process Set 3; null when no tonemap program
};

// Resolves each layout group in one place so every subsystem consumes the same
// LayoutSets:
//   - main uses the forward material program;
//   - skybox uses the skybox program alone, which declares only the global Set 0;
//   - tonemap uses the tonemap program alone, which declares the post-process Set 3.
// Throws std::invalid_argument when the material path is empty.
[[nodiscard]] ShaderLayouts resolveShaderLayouts(
    const DescriptorSetLayoutLibrary& library,
    const ShaderPrograms& programs);

}  // namespace render
