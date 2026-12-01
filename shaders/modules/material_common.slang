#language slang 2026
module material_common;

// --- Material texture slots -------------------------------------------------
// The INDEX IS THE SLOT.  0..4 follow resource::MaterialTextureSlot
// (src/resource/gltf_importer.hpp), which is glTF's field order:
//   baseColor -> metallicRoughness -> normal -> occlusion -> emissive.
//
// The array size must equal kMaterialSlotCount; the element count is checked
// against the descriptor set layout at startup.
public static const int kBaseColorSlot = 0;
public static const int kMetallicRoughnessSlot = 1;
public static const int kNormalSlot = 2;
public static const int kOcclusionSlot = 3;
public static const int kEmissiveSlot = 4;
public static const int kMaterialSlotCount = 5;

public [[vk::binding(0, 1)]]  Texture2D maps[kMaterialSlotCount];
public [[vk::binding(1, 1)]]  SamplerState samplers[kMaterialSlotCount];

// Push constant
public struct PushConstants {
    public float4 baseColorFactor;
    public float4 emissiveFactor;
    public float metallicFactor;
    public float roughnessFactor;
    public float normalScale;
    public float occlusionStrength;
    public float alphaMaskCutoff; // Alpha cutoff threshold
    public float clearcoatFactor; // KHR_materials_clearcoat
    public float clearcoatRoughness;
    public float clearcoatNormalScale;
    public uint flags; // Material properites
};
[[vk::push_constant]] public ConstantBuffer<PushConstants> material;