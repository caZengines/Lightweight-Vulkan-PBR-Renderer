module lights;

import brdf;
import frames_uniforms;

// Matches render::GpuLight. Directions point from the surface to the source.
struct GpuLight {
    float4 positionType;
    float4 energy;
    float4 axisX;
    float4 axisY;
};

[[vk::binding(3, 0)]] StructuredBuffer<GpuLight> sceneLights;

public struct LightingSurface {
    public float3 position;
    public float3 V;
    public float3 N;
    public float3 diffuse;
    public float3 f0;
    public float roughness;
    public float3 coatN;
    public float coatFactor;
    public float coatRoughness;
};

// Includes the incident cosine. Clamp the lobe width for finite highlights.
float specularWeight(float3 N, float3 H, float3 V, float3 L, float roughness) {
    float NoV = saturate(dot(N, V));
    float NoL = saturate(dot(N, L));
    float r = max(roughness, 0.045);
    return DistributionGGX(saturate(dot(N, H)), r) * GeometrySmith(NoV, NoL, r)
         / max(4.0 * NoV, 1e-5);
}

float3 shadeDirection(LightingSurface s, float3 L) {
    float3 h = s.V + L;
    float3 H = h * rsqrt(max(dot(h, h), 1e-10));
    float VoH = saturate(dot(s.V, H));
    float3 F = FresnelSchlick(VoH, s.f0);
    float3 result = (1.0 - F) * s.diffuse * saturate(dot(s.N, L))
                  + F * specularWeight(s.N, H, s.V, L, s.roughness);
    if (s.coatFactor > 0.0) {
        float coatF = s.coatFactor * (0.04 + 0.96 * pow(1.0 - VoH, 5.0));
        result = result * (1.0 - coatF)
               + coatF * specularWeight(s.coatN, H, s.V, L, s.coatRoughness);
    }
    return result;
}

float3 shadeRectangle(LightingSurface s, GpuLight light, float3 toCenter) {
    float3 x = light.axisX.xyz;
    float3 y = light.axisY.xyz;
    // Each midpoint represents one quarter of the area, facing local -Z.
    float3 areaNormal = cross(y, x);
    float3 sum = 0.0;
    [unroll]
    for (int i = 0; i < 4; ++i) {
        float3 delta = toCenter + ((i & 1) != 0 ? 0.5 : -0.5) * x
                                + ((i & 2) != 0 ? 0.5 : -0.5) * y;
        float d2 = max(dot(delta, delta), 1e-6);
        float3 L = delta * rsqrt(d2);
        float projected = dot(areaNormal, -L);
        float weight = light.energy.w > 0.0 ? abs(projected) : max(projected, 0.0);
        sum += shadeDirection(s, L) * (weight / d2);
    }
    return sum;
}

public float3 directLighting(LightingSurface s) {
    float3 sum = 0.0;
    for (uint i = 0; i < ubo.lightCount; ++i) {
        GpuLight light = sceneLights[i];
        float3 energy = max(light.energy.rgb, 0.0);
        float3 delta = light.positionType.xyz - s.position;
        if (light.positionType.w == 0.0) {
            sum += energy * shadeDirection(s, light.axisX.xyz);
        } else if (light.positionType.w == 1.0) {
            float d2 = dot(delta, delta);
            float range = light.energy.w;
            if (d2 < 1e-6 || (range > 0.0 && d2 >= range * range)) continue;
            float q = range > 0.0 ? d2 / (range * range) : 0.0;
            sum += energy * shadeDirection(s, delta * rsqrt(d2)) * ((1.0 - q*q) / d2);
        } else {
            sum += energy * shadeRectangle(s, light, delta);
        }
    }
    return sum;
}
