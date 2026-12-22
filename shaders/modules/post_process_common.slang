module post_process_common;

public[[vk::binding(0, 3)]] Texture2D sceneHdr;
public[[vk::binding(1, 3)]] SamplerState sceneHdrSampler;

[[vk::push_constant]] public ConstantBuffer<float> exposure;