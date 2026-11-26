module material_extension;

// --- Extension: KHR_texture_transform begin ---
public[[vk::constant_id(5)]] const uint kHasTextureTransform = 0;

public struct TexturesTransform {
    // per slot for 2 float4：
    // row0 = (m00, m01, offset.x, 0)
    // row1 = (m10, m11, offset.y, 0)
    public float4 rows[10];
};

public[[vk::binding(2, 1)]] ConstantBuffer<TexturesTransform> textureTransforms;

public float2 applyTextureTransform(uint slot, float2 uv) {
    if (kHasTextureTransform == 0) {
        return uv;
    }

    const float4 r0 = textureTransforms.rows[slot * 2 + 0];
    const float4 r1 = textureTransforms.rows[slot * 2 + 1];
    return float2(dot(r0.xy, uv) + r0.z,
                  dot(r1.xy, uv) + r1.z);
}

// --- KHR_texture_transform end ---