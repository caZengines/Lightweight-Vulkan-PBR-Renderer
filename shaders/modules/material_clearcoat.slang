module material_clearcoat;
import material_common;

public[[vk::constant_id(6)]] const uint kHasClearcoat = 0;

public struct ClearcoatTransforms {
    public float4 rows[6]; // 3 slots * 2
}

public static const int kClearcoatTextureSlot = 0;
public static const int kClearcoatRoughnessSlot = 1;
public static const int kClearcoatNormal = 2;


public[[vk::binding(3, 1)]] Texture2D clearcoatMaps[3];
public[[vk::binding(4, 1)]] SamplerState clearcoatSamplers[3];
public[[vk::binding(5, 1)]] ConstantBuffer<ClearcoatTransforms> clearcoatTransforms;

public float2 applyClearcoatTextureTransform(uint slot, float2 uv) {
    if (kHasClearcoat == 0) return uv;
    const float4 r0 = clearcoatTransforms.rows[slot * 2 + 0];
    const float4 r1 = clearcoatTransforms.rows[slot * 2 + 1];
    return float2(dot(r0.xy, uv) + r0.z,
                  dot(r1.xy, uv) + r1.z);
}