#language slang 2026
import common;
import brdf;
import material_common;
import material_extension;
import material_clearcoat;
import material_uv;

struct VertexInput {
    float3 inPosition;
    float2 inTexCoord0 : TEXCOORD0;
    float2 inTexCoord1 : TEXCOORD1; 
    float3 inNormal;
    float4 inTangent;
};

struct VertexOutput {
    float4 pos : SV_POSITION;

    float2 UV0 : TEXCOORD0;
    float2 UV1 : TEXCOORD1;
    float3 fragTangentLightDir;
    float3 fragTangentViewDir;
    float3 worldPos;
};

struct InstanceData {
    float4x4 model;
};

struct Light {
    float4 position;
    float4 color;
    float intensity;
};

struct UniformBuffer {
    float4x4 view;
    float4x4 proj;
    float4 cameraPos;
    Light light;
};

[[vk::binding(0, 0)]] ConstantBuffer<UniformBuffer> ubo;


[shader("vertex")]
VertexOutput vertMain(VertexInput Input, InstanceData instance) {
    VertexOutput Output;

    float4x4 instanceModel = instance.model;

    float4 worldPosition = mul(instanceModel, float4(Input.inPosition, 1.0));

    Output.pos = mul(ubo.proj, mul(ubo.view, worldPosition));
    Output.UV0 = Input.inTexCoord0;
    Output.UV1 = Input.inTexCoord1;
    Output.worldPos = worldPosition.xyz;

    //create TBN Matrix
    float3 N = normalize(mul((float3x3)instanceModel, Input.inNormal));
    float3 T = normalize(mul((float3x3)instanceModel, Input.inTangent.xyz));
    T = normalize(T - dot(T, N) * N);
    float3 B = cross(N, T) * Input.inTangent.w;

    float3 worldLightDir = ubo.light.position.xyz - worldPosition.xyz;
    float3 worldViewDir = ubo.cameraPos.xyz - worldPosition.xyz;
    //Transfer World Space to Tangent Space
    Output.fragTangentLightDir = float3(
        dot(worldLightDir, T),
        dot(worldLightDir, B),
        dot(worldLightDir, N)
    );
    Output.fragTangentViewDir = float3(
        dot(worldViewDir, T),
        dot(worldViewDir, B),
        dot(worldViewDir, N)
    );
    
    return Output;
}

[shader("fragment")]
float4 fragMain(VertexOutput inVert) : SV_Target {
    // === MATERIAL PROPERTY SAMPLING ===
    // Sample base color texture and apply material color factor
    float4 baseColor;
    float2 baseColorUv = applyTextureTransform(
        kBaseColorSlot, selectUv(kBaseColorUvSet, inVert.UV0, inVert.UV1));
    baseColor = maps[kBaseColorSlot].Sample(samplers[kBaseColorSlot], baseColorUv) * material.baseColorFactor;

    // Sample metallic-roughness texture (metallic=B channel, roughness=G channel)
    float2 metallicRoughnessUv = applyTextureTransform(
        kMetallicRoughnessSlot, selectUv(kMetallicRoughnessUvSet, inVert.UV0, inVert.UV1));
    float2 metallicRoughness = maps[kMetallicRoughnessSlot].Sample(samplers[kMetallicRoughnessSlot], metallicRoughnessUv).bg;
    float metallic = metallicRoughness.x * material.metallicFactor;
    float roughness = metallicRoughness.y * material.roughnessFactor;

    // Sample ambient occlusion (typically stored in red channel)
    float2 occlusionUv = applyTextureTransform(
        kOcclusionSlot, selectUv(kOcclusionUvSet, inVert.UV0, inVert.UV1));
    float ao = maps[kOcclusionSlot].Sample(samplers[kOcclusionSlot], occlusionUv).r;
    ao = lerp(1.0, ao, material.occlusionStrength);
    // Sample emissive texture for self-illuminating materials
    float2 emissiveUv = applyTextureTransform(
        kEmissiveSlot, selectUv(kEmissiveUvSet, inVert.UV0, inVert.UV1));
    float3 emissive = maps[kEmissiveSlot].Sample(samplers[kEmissiveSlot], emissiveUv).rgb;

    float3 N;
    float2 normalUv = applyTextureTransform(
        kNormalSlot, selectUv(kNormalUvSet, inVert.UV0, inVert.UV1));
    float3 tn = maps[kNormalSlot].Sample(samplers[kNormalSlot], normalUv).rgb;
    tn.xyz = tn.xyz * 2 - 1.0;
    tn.xy = tn.xy * material.normalScale;
    tn.z = sqrt(max(0.0, 1.0 - dot(tn.xy, tn.xy)));
    N = normalize(tn);

    float ccFactor = material.clearcoatFactor;
    float ccRoughness = material.clearcoatRoughness;
    float3 Ncc = N;
    if (kHasClearcoat != 0) {
        float2 ccUv = applyClearcoatTextureTransform(
            0, selectUv((material.flags >> 1) & 1, inVert.UV0, inVert.UV1));
        ccFactor *= clearcoatMaps[0].Sample(clearcoatSamplers[0], ccUv).r;

        float2 ccRoughUv = applyClearcoatTextureTransform(
            1, selectUv((material.flags >> 2) & 1, inVert.UV0, inVert.UV1));
        ccRoughness *= clearcoatMaps[1].Sample(clearcoatSamplers[1], ccRoughUv).g;

        float2 ccNormalUv = applyClearcoatTextureTransform(
            2, selectUv((material.flags >> 3) & 1, inVert.UV0, inVert.UV1));
        float3 tncc = clearcoatMaps[2].Sample(clearcoatSamplers[2], ccNormalUv).rgb;
        tncc = tncc * 2.0 - 1.0;
        tncc.xy *= material.clearcoatNormalScale;
        tncc.z = sqrt(max(0.0, 1.0 - dot(tncc.xy, tncc.xy)));
        Ncc = normalize(tncc);
    }

    // === PBR MATERIAL SETUP ===
    // Non-metals: low reflectance (~0.04), Metals: colored reflectance from base color
    float3 f0 = float3(0.04, 0.04, 0.04);
    f0 = lerp(f0, baseColor.rgb, metallic);

    // Initialize outgoing radiance accumulator
    float3 Lo = float3(0.0, 0.0, 0.0);

    // Calculate light direction and attenuation
    float3 L = normalize(inVert.fragTangentLightDir);
    float3 V = normalize(inVert.fragTangentViewDir);
    float3 H = normalize(L + V);
    float distance = length(inVert.fragTangentLightDir);
    float attenuation = 1.0 / (distance * distance); // Inverse square falloff
    float3 radiance = ubo.light.color.rgb * ubo.light.intensity * attenuation;

    // === BRDF EVALUATION ===
    float NdotL = max(dot(N, L), 0.0); // Lambertian falloff
    float NdotV = max(dot(N, V), 0.0); // View angle
    float NdotH = max(dot(N, H), 0.0);
    float HdotV = max(dot(H, V), 0.0); // For Fresnel calculation


    // Evaluate Cook-Torrance BRDF components
    float D = DistributionGGX(NdotH, roughness); // Normal distribution
    float G = GeometrySmith(NdotV, NdotL, roughness);
    float3 F = FresnelSchlick(HdotV, f0);

    // Calculate specular BRDF
    float3 numerator = D * G * F;
    float denominator = 4 * NdotV * NdotL + 0.0001;
    float3 specular = numerator / denominator;

    float3 kS = F;
    float3 kD = float3(1.0, 1.0, 1.0) - kS;
    kD *= 1.0 - metallic;
    float3 baseDiffuse = kD * diffuseBRDF(baseColor.rgb);
    float3 baseSpecular = specular;

    // --- clearcoat ---
    float NdotVcc = saturate(dot(Ncc, V));
    float F_coat = saturate((0.04 + 0.96 * pow(1.0 - NdotVcc, 5.0)) * ccFactor);
    float3 invF = float3(1.0 - F_coat);

    float3 ccSpec = float3(0.0);
    if (F_coat > 0.0) {
        float NdotLcc = saturate(dot(Ncc, L));
        float NdotHcc = saturate(dot(Ncc, H));
        float Dcc = DistributionGGX(NdotHcc, ccRoughness);
        float Gcc = GeometrySmith(NdotVcc, NdotLcc, ccRoughness);
        ccSpec = (Dcc * Gcc * F_coat) / (4.0 * NdotVcc * NdotLcc + 0.0001)
           * radiance * NdotLcc;
    }

    float3 baseLo = (baseDiffuse + baseSpecular) * invF * radiance * NdotL;
    Lo = baseLo + ccSpec;

    // Add simple ambient lighting (should be replaced with IBL in production)
    float3 ambient = float3(0.03) * baseColor.rgb * ao * invF;
    float3 ccAmbient = float3(0.03) * F_coat * ao;

    float3 emission = emissive * material.emissiveFactor.rgb * invF;
    float3 color =emission + Lo + ambient + ccAmbient;

    // === HDR TONE MAPPING AND GAMMA CORRECTION ===
    // Apply Reinhard tone mapping to compress HDR values to [0,1] range
    color = color / (color + float3(1.0, 1.0, 1.0));

    return float4(color, baseColor.a);
}

// just for particle test, it should be cleared at a later time
struct Particle {
    float4 position;
    float4 velocity;
    float4 color;
};
[[vk::binding(0, 2)]] StructuredBuffer<Particle> particleIn;

struct ParticleVertexOutput {
    float4 pos : SV_POSITION;
    float4 color : COLOR0;
    float pointSize : SV_PointSize;
};

struct ParticleFragInput {
    float4 pos : SV_POSITION;
    float4 color : COLOR0;
};

[shader("vertex")]
ParticleVertexOutput particleVertMain(uint vertexId : SV_VertexID) {
    const Particle p = particleIn[vertexId];
    ParticleVertexOutput o;

    o.pos = mul(ubo.proj, mul(ubo.view, float4(p.position.xyz, 1.0)));
    o.color = p.color;
    o.pointSize = 2.0;
    return o;
}

[shader("fragment")]
float4 particleFragMain(ParticleFragInput i) : SV_Target {
    return i.color;
}
