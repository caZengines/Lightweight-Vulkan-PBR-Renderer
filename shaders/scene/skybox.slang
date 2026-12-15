import frames_uniforms;

struct VSInput {
    float3 inPosition;
};

struct VSOut {
    float4 pos : SV_POSITION;

    float3 Direction;
};

[shader("vertex")]
VSOut skyboxVertMain(VSInput input) {
    VSOut out;
    float3x3 viewRot = (float3x3)ubo.view;
    float3x3 invViewRot = transpose(viewRot);

    float4 clipPosition = mul(ubo.proj, float4(input.inPosition, 1.0));
    out.pos = clipPosition.xyww;

    // 视图空间 -> 世界空间
    out.Direction = mul(invViewRot, input.inPosition);
    return out;
}

[shader("fragment")]
float4 skyboxFragMain(VSOut in) : SV_TARGET {
    float3 dir = float3(in.Direction.x, in.Direction.y, -in.Direction.z);
    return environmentMap.Sample(environmentSampler, dir);
}
