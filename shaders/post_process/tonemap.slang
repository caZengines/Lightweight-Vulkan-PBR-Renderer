#language slang 2026
import post_process_common;
import frames_uniforms;
#include "fullscreen_triangle.slang"

float3 tonemapACESApprox(float3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 hableCurve(float3 x) {
    const float A = 0.15;
    const float B = 0.50;
    const float C = 0.10;
    const float D = 0.20;
    const float E = 0.02;
    const float F = 0.30;
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

float3 tonemapFilmic(float3 c) {
    const float exposureBias = 2.0;
    float3 curr = hableCurve(c * exposureBias);
    float3 white = hableCurve(float3(11.2, 11.2, 11.2));
    return saturate(curr / white);
}

float3 tonemapReinhard(float3 c) {
    return c / (c + 1.0);
}

[shader("fragment")]
float4 tonemapFragMain(PostProcessVSOut in) {
    float3 hdr = sceneHdr.Sample(sceneHdrSampler, in.uv).rgb;
    if (ubo.debugView != 0) return float4(saturate(hdr), 1.0);
    float3 c = hdr * exposure;

    c = tonemapReinhard(c);

    return float4(c, 1.0);
}
