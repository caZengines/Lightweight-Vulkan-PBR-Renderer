#language slang 2026

[[vk::binding(0, 0)]] Texture2D<float4> atlas;
[[vk::binding(0, 1)]] SamplerState atlasSampler;

// Match the ImGui Vulkan vertex shader. The attachment encodes linear RGB to sRGB.
[shader("fragment")]
float4 main(float4 color : COLOR0, float2 uv : TEXCOORD0) : SV_Target {
    float4 c = color * atlas.Sample(atlasSampler, uv);
    float3 linear = select(c.rgb <= 0.04045, c.rgb / 12.92, pow((c.rgb + 0.055) / 1.055, 2.4));
    return float4(linear, c.a);
}
