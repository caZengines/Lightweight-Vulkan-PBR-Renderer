module ibl_lighting;

import frames_uniforms;

[[vk::binding(4, 0)]] TextureCube<float4> irradianceMap;
[[vk::binding(5, 0)]] TextureCube<float4> prefilteredMap;
[[vk::binding(6, 0)]] Texture2D<float4> brdfLut;

// The irradiance bake already includes the Lambertian 1/pi.
public float3 diffuseIbl(float3 normal) {
    return irradianceMap.SampleLevel(environmentSampler, environmentDirection(normal), 0).rgb * ubo.environmentIntensity;
}

public float3 integratedBrdf(float3 f0, float NoV, float roughness) {
    float2 ab = brdfLut.SampleLevel(environmentSampler, saturate(float2(NoV, roughness)), 0).rg;
    return f0 * ab.x + ab.y;
}

public float3 specularIbl(float3 reflection, float roughness) {
    uint w, h, levels;
    prefilteredMap.GetDimensions(0, w, h, levels);
    float lod = saturate(roughness) * (levels - 1);
    return prefilteredMap.SampleLevel(environmentSampler, environmentDirection(reflection), lod).rgb * ubo.environmentIntensity;
}
