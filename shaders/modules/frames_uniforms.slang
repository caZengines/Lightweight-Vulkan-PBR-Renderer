module frame_uniforms;

public struct UniformBuffer {
    public float4x4 view;
    public float4x4 proj;
    public float4 cameraPos;
    public uint32_t featureMask;
    public uint32_t lightCount;
};

public[[vk::binding(0, 0)]] ConstantBuffer<UniformBuffer> ubo;
public[[vk::binding(1, 0)]] TextureCube environmentMap;
public[[vk::binding(2, 0)]] SamplerState environmentSampler;
