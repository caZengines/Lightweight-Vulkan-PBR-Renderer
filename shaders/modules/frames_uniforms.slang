module frame_uniforms;

public struct UniformBuffer {
    public float4x4 view;
    public float4x4 proj;
    public float4 cameraPos;
    public uint32_t featureMask;
    public uint32_t lightCount;
    public float environmentIntensity;
    public float environmentRotation;
    public uint32_t debugView;
};

public[[vk::binding(0, 0)]] ConstantBuffer<UniformBuffer> ubo;
public[[vk::binding(1, 0)]] TextureCube environmentMap;
public[[vk::binding(2, 0)]] SamplerState environmentSampler;

public bool isOrthographic() {
    return ubo.proj[3][3] == 1.0;
}

// Orthographic rays all travel along the camera's local -Z axis.
public float3 cameraForward() {
    return mul(transpose((float3x3)ubo.view), float3(0, 0, -1));
}

public float3 environmentDirection(float3 v) {
    float s, c;
    sincos(ubo.environmentRotation, s, c);
    return float3(c * v.x - s * v.z, v.y, s * v.x + c * v.z);
}
