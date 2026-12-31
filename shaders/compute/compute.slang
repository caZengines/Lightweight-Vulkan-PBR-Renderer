// Equirectangular panorama -> Vulkan cube layers (+X, -X, +Y, -Y, +Z, -Z).
[[vk::binding(0, 1)]] Texture2D<float4> panorama;
[[vk::binding(1, 1)]] SamplerState panoramaSampler;
[[vk::binding(2, 1)]] [vk::image_format("rgba16f")] RWTexture2DArray<float4> cubeFaces;

float3 faceDirection(uint face, float2 p) {
    switch (face) {
        case 0: return float3( 1,   -p.y, -p.x);
        case 1: return float3(-1,   -p.y,  p.x);
        case 2: return float3( p.x,  1,    p.y);
        case 3: return float3( p.x, -1,   -p.y);
        case 4: return float3( p.x, -p.y,  1);
        default:return float3(-p.x, -p.y, -1);
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csMain(uint3 id : SV_DispatchThreadID) {
    uint w, h, layers;
    cubeFaces.GetDimensions(w, h, layers);
    if (id.x >= w || id.y >= h || id.z >= layers) return;

    float2 p = (float2(id.xy) + 0.5) * (2.0 / float2(w, h)) - 1.0;
    float3 d = normalize(faceDirection(id.z, p));
    // The first row in the Radiance image is the north pole.
    const float pi = 3.14159265359;
    float longitude = (d.x == 0 && d.z == 0) ? 0.0 : atan2(d.z, d.x);
    float2 uv = float2(0.5 + longitude / (2.0 * pi), acos(clamp(d.y, -1.0, 1.0)) / pi);
    cubeFaces[id] = panorama.SampleLevel(panoramaSampler, uv, 0);
}
