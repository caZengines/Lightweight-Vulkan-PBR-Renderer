#language slang 2026
import post_process_common;
#include "fullscreen_triangle.slang"

float3 tonemapACESApprox(float3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

[shader("fragment")]
float4 tonemapFragMain(PostProcessVSOut in) {
    float3 hdr = sceneHdr.Sample(sceneHdrSampler, in.uv).rgb;
    float3 c = hdr * exposure;

    c = tonemapACESApprox(c);

    return float4(c, 1.0);
}
