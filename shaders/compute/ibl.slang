import common;
import brdf;
import cube_direction;

[[vk::binding(0, 1)]] TextureCube<float4> sourceCube;
[[vk::binding(1, 1)]] SamplerState sourceSampler;
// One storage view per dispatch. The LUT uses a single array layer.
[[vk::binding(2, 1)]] [vk::image_format("rgba16f")] RWTexture2DArray<float4> target;
[[vk::push_constant]] ConstantBuffer<float> roughness;

float2 hammersley(uint i, uint count) {
    return float2((i + 0.5) / count, reversebits(i) * 2.3283064365386963e-10);
}

float3 toWorld(float3 local, float3 n) {
    float3 up = abs(n.z) < 0.999 ? float3(0, 0, 1) : float3(1, 0, 0);
    float3 t = normalize(cross(up, n));
    return t * local.x + cross(n, t) * local.y + n * local.z;
}

float3 sampleGGX(float2 xi, float r) {
    float alpha = r * r;
    float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (alpha * alpha - 1.0) * xi.y));
    float sinTheta = sqrt(saturate(1.0 - cosTheta * cosTheta));
    float phi = 2.0 * PI * xi.x;
    return float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

// Match the solid angle of a sample to the average source cube texel.
float sourceLod(float pdf, uint samples) {
    uint w, h;
    sourceCube.GetDimensions(w, h);
    float texelAngle = 4.0 * PI / (6.0 * w * h);
    return max(0.0, -0.5 * log2(max(samples * pdf * texelAngle, 1e-12)));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void irradianceMain(uint3 id : SV_DispatchThreadID) {
    uint w, h, layers;
    target.GetDimensions(w, h, layers);
    if (id.x >= w || id.y >= h) return;
    float3 n = normalize(faceDirection(id.z, (id.xy + 0.5) * 2.0 / float2(w, h) - 1.0));
    const uint count = 1024;
    float3 sum = 0;
    // With pdf = cos(theta)/pi the average directly stores E / pi.
    for (uint i = 0; i < count; ++i) {
        float2 xi = hammersley(i, count);
        float phi = 2.0 * PI * xi.x;
        float3 local = float3(sqrt(xi.y) * float2(cos(phi), sin(phi)), sqrt(1.0 - xi.y));
        float3 l = toWorld(local, n);
        sum += sourceCube.SampleLevel(sourceSampler, l, sourceLod(local.z / PI, count)).rgb;
    }
    target[id] = float4(sum / count, 1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void prefilterMain(uint3 id : SV_DispatchThreadID) {
    uint w, h, layers;
    target.GetDimensions(w, h, layers);
    if (id.x >= w || id.y >= h) return;
    float3 n = normalize(faceDirection(id.z, (id.xy + 0.5) * 2.0 / float2(w, h) - 1.0));
    if (roughness == 0.0) {
        target[id] = sourceCube.SampleLevel(sourceSampler, n, 0);
        return;
    }
    const uint count = 512;
    float3 sum = 0;
    float weight = 0;
    // Split-sum assumes V = R = N, so the reflected direction pdf is D/4.
    for (uint i = 0; i < count; ++i) {
        float3 halfDir = sampleGGX(hammersley(i, count), roughness);
        float3 l = reflect(float3(0, 0, -1), halfDir);
        if (l.z <= 0) continue;
        float pdf = DistributionGGX(halfDir.z, roughness) * 0.25;
        sum += sourceCube.SampleLevel(sourceSampler, toWorld(l, n), sourceLod(pdf, count)).rgb * l.z;
        weight += l.z;
    }
    target[id] = float4(sum / max(weight, EPSILON), 1);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void brdfMain(uint3 id : SV_DispatchThreadID) {
    uint w, h, layers;
    target.GetDimensions(w, h, layers);
    if (id.x >= w || id.y >= h) return;
    float2 uv = (id.xy + 0.5) / float2(w, h);
    float NoV = uv.x;
    float3 v = float3(sqrt(1.0 - NoV * NoV), 0, NoV);
    float k = uv.y * uv.y * 0.5;
    const uint count = 1024;
    float2 ab = 0;
    for (uint i = 0; i < count; ++i) {
        float3 hDir = sampleGGX(hammersley(i, count), uv.y);
        float VoH = saturate(dot(v, hDir));
        float NoL = 2.0 * VoH * hDir.z - NoV;
        if (NoL <= 0) continue;
        // Smith-Schlick for IBL, with the NoV factor cancelled analytically.
        float vis = NoL * VoH / ((NoL * (1.0 - k) + k) * (NoV * (1.0 - k) + k) * hDir.z);
        float fc = pow(1.0 - VoH, 5.0);
        ab += float2(1.0 - fc, fc) * vis;
    }
    target[id] = float4(ab / count, 0, 1);
}
