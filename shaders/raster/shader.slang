#language slang 2026
import common;
import brdf;
import lights;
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

    float3 worldViewDir = ubo.cameraPos.xyz - inVert.worldPos;
    float3 V = normalize(worldViewDir);
    // calculate reflect direction;
    float3 R = reflect(-V, N_w);

    float maxLod = 5.0f;
    // === clearcoat ===
    float ccFactor = 0.0;
    float3 Ncc = N_w;
    float ccRoughness = material.clearcoatRoughness;
    float F_coat = 0.0;
    float3 invF = float3(1.0);

    float3 ccAmbient = float3(0.0);
    if (kHasClearcoat != 0 && ((ubo.featureMask & FEATURE_CLEARCOAT) != 0u)) {
        ccFactor = material.clearcoatFactor;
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

        float NdotVcc = saturate(dot(Ncc, V));
        F_coat = saturate((0.04 + 0.96 * pow(1.0 - NdotVcc, 5.0)) * ccFactor);
        if (F_coat > 0.0) {
            invF = float3(1.0 - F_coat);
            // Calculate clearcoat reflection
            float3 Rcc = reflect(-V, Ncc);
            float3 ccEnv = environmentMap.SampleLevel(
                                             environmentSampler, Rcc, ccRoughness * maxLod) .rgb;
            ccAmbient = ccEnv * F_coat * ao;
        }
    }

    // === ENVIRONMENT LIGHTING ===
    float NdotV = max(dot(N_w, V), 0.0); // View angle
    float3 F = FresnelSchlick(NdotV, f0);
    float3 kD = (float3(1.0, 1.0, 1.0) - F) * (1.0 - metallic);

    // specular reflection approximation
    float3 envSpec = environmentMap.SampleLevel(environmentSampler, R, roughness * maxLod).rgb;
    // Rough diffuse reflection approximation
    float3 envDiff = environmentMap.SampleLevel(environmentSampler, N_w, maxLod).rgb;

    float3 envSpecTerm = envSpec * EnvBRDFApprox(f0, roughness, NdotV);
    float3 ambient = (envDiff * kD * baseColor.rgb + envSpecTerm) * ao * invF;

    float3 emission = emissive * material.emissiveFactor.rgb * invF;
    LightingSurface surface;
    surface.position = inVert.worldPos;
    surface.V = V;
    surface.N = N_w;
    surface.diffuse = diffuseBRDF(baseColor.rgb * (1.0 - metallic));
    surface.f0 = f0;
    surface.roughness = roughness;
    surface.coatN = Ncc;
    surface.coatFactor = ccFactor;
    surface.coatRoughness = ccRoughness;
    float3 color = emission + ambient + ccAmbient + directLighting(surface);

    return float4(color, baseColor.a);
}
