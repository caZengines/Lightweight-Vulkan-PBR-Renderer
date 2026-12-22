struct PostProcessVSOut {
    float4 pos : SV_POSITION;
    float2 uv : TEXCOORD0;
};

// Shared fullscreen triangle generated from SV_VertexID. Post-process
// fragment shaders include this source so every pass reuses the same vertex
// entry point and needs no vertex buffer layout.
[shader("vertex")]
PostProcessVSOut postProcessVertMain(uint vid: SV_VertexID) {
    PostProcessVSOut out;
    float2 uv = float2((vid << 1) & 2, vid & 2);
    out.uv = uv;
    out.pos = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return out;
}
