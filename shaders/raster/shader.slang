#language slang 2026
import common;
import brdf;
import frames_uniforms;
import material_common;
import material_extension;
import material_clearcoat;
import material_uv;

struct VertexInput {
    float3 inPosition : POSITION;
    float2 inTexCoord0 : TEXCOORD0;
    float2 inTexCoord1 : TEXCOORD1; 
    float3 inNormal : NORMAL;
    float4 inTangent : TANGENT;
};

struct VertexOutput {
    float4 pos : SV_POSITION;

    float2 UV0 : TEXCOORD0;
    float2 UV1 : TEXCOORD1;
    float3 worldNormal;
    float4 worldTangent;
    float3 worldPos;
};

struct InstanceData {
    float4x4 model;
    float3x3 normalMat;
};


[shader("vertex")]
VertexOutput vertMain(VertexInput Input, InstanceData instance) {
    VertexOutput Output;

    float4x4 instanceModel = instance.model;

    float4 worldPosition = mul(instanceModel, float4(Input.inPosition, 1.0));

    Output.pos = mul(ubo.proj, mul(ubo.view, worldPosition));
    Output.UV0 = Input.inTexCoord0;
    Output.UV1 = Input.inTexCoord1;
    Output.worldPos = worldPosition.xyz;

    // create TBN Matrix
    float3 N = normalize(mul(instance.normalMat, Input.inNormal));
    float3 T = normalize(mul((float3x3)instanceModel, Input.inTangent.xyz));
    T = normalize(T - dot(T, N) * N);

    // Transfer Tangent Space to World Space
    Output.worldNormal = N;
    Output.worldTangent = float4(T, Input.inTangent.w);
    
    return Output;
}

float3 EnvBRDFApprox(float3 f0, float roughness, float NdotV) {
    const float4 c0 = float4(-1, -0.0275, -0.572, 0.022);
    const float4 c1 = float4(1, 0.0425, 1.04, -0.04);
    float4 r = roughness * c0 + c1;

    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    float2 AB = float2(-1.04, 1.04) * a004 + r.zw;

    return f0 * AB.x + AB.y;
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

    float3 N_w;
    float2 normalUv = applyTextureTransform(
        kNormalSlot, selectUv(kNormalUvSet, inVert.UV0, inVert.UV1));
    float3 tn = maps[kNormalSlot].Sample(samplers[kNormalSlot], normalUv).rgb;
    tn.xyz = tn.xyz * 2 - 1.0;
    tn.xy = tn.xy * material.normalScale;
    tn.z = sqrt(max(0.0, 1.0 - dot(tn.xy, tn.xy)));
    // build TBN
    float3 N = normalize(inVert.worldNormal);
    float3 T = normalize(
        inVert.worldTangent.xyz -
        N * dot(N, inVert.worldTangent.xyz)
    );
    float3 B = cross(N, T) * inVert.worldTangent.w;
    N_w = normalize(
        T * tn.x +
        B * tn.y +
        N * tn.z
    );

    // === PBR MATERIAL SETUP ===
    // Non-metals: low reflectance (~0.04), Metals: colored reflectance from base color
    float3 f0 = float3(0.04, 0.04, 0.04);
    f0 = lerp(f0, baseColor.rgb, metallic);

    // Initialize outgoing radiance accumulator
    float3 Lo = float3(0.0, 0.0, 0.0);

    // Calculate light direction and attenuation
    float3 worldLightDir = ubo.light.position.xyz - inVert.worldPos;
    float3 worldViewDir = ubo.cameraPos.xyz - inVert.worldPos;
    float3 L = normalize(worldLightDir);
    float3 V = normalize(worldViewDir);
    float3 H = normalize(L + V);
    float distance = length(worldLightDir);
    float attenuation = 1.0 / (distance * distance); // Inverse square falloff
    float3 radiance = ubo.light.color.rgb * ubo.light.intensity * attenuation;
    // calculate reflect direction;
    float3 R = reflect(-V, N_w);

    float maxLod = 5.0f;
    // === clearcoat ===
    float ccFactor = material.clearcoatFactor;
    float ccRoughness = material.clearcoatRoughness;
    float3 Ncc = N_w;
    float NdotVcc = saturate(dot(Ncc, V));
    float F_coat = 0.0;
    float3 invF = 1;

    float3 ccSpec = float3(0.0);
    float3 ccAmbient = float3(0.0);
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
        Ncc = normalize(
            T * tncc.x +
            B * tncc.y +
            N * tncc.z
        );

        F_coat = saturate((0.04 + 0.96 * pow(1.0 - NdotVcc, 5.0)) * ccFactor);
        float3 invF = float3(1.0 - F_coat);
        if (F_coat > 0.0) {
            float NdotLcc = saturate(dot(Ncc, L));
            float NdotHcc = saturate(dot(Ncc, H));
            float Dcc = DistributionGGX(NdotHcc, ccRoughness);
            float Gcc = GeometrySmith(NdotVcc, NdotLcc, ccRoughness);
            ccSpec = (Dcc * Gcc * F_coat) / (4.0 * NdotVcc * NdotLcc + 0.0001)
           * radiance * NdotLcc;
            // Calculate clearcoat reflection
            float3 Rcc = reflect(-V, Ncc);
            float3 ccEnv = environmentMap.SampleLevel(
                                             environmentSampler, Rcc, ccRoughness * maxLod) .rgb;
            float3 ccAmbient = ccEnv * F_coat * ao;
        }
    }

    // === BRDF EVALUATION ===
    float NdotL = max(dot(N_w, L), 0.0); // Lambertian falloff
    float NdotV = max(dot(N_w, V), 0.0); // View angle
    float NdotH = max(dot(N_w, H), 0.0);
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

    float3 baseLo = (baseDiffuse + baseSpecular) * invF * radiance * NdotL;
    Lo = baseLo + ccSpec;

    // specular reflection approximation
    float3 envSpec = environmentMap.SampleLevel(environmentSampler, R, roughness * maxLod).rgb;
    // Rough diffuse reflection approximation
    float3 envDiff = environmentMap.SampleLevel(environmentSampler, N_w, maxLod).rgb;

    float3 envSpecTerm = envSpec * EnvBRDFApprox(f0, roughness, NdotV);
    float3 ambient = (envSpec * kD * baseColor.rgb + envSpecTerm) * ao * invF;

    float3 emission = emissive * material.emissiveFactor.rgb * invF;
    float3 color =emission + Lo + ambient + ccAmbient;

    // === HDR TONE MAPPING AND GAMMA CORRECTION ===
    // Apply Reinhard tone mapping to compress HDR values to [0,1] range
    color = color / (color + float3(1.0, 1.0, 1.0));

    return float4(color, baseColor.a);
}

// --- just for particle test, it should be cleared at a later time --- //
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
// --------------------------------------------------------------------- //
