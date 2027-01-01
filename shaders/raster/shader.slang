#language slang 2026
import common;
import brdf;
import lights;
import ibl_lighting;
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

bool enabled(uint mask) {
    return (ubo.featureMask & mask) != 0u;
}

[shader("fragment")]
float4 fragMain(VertexOutput inVert) : SV_Target {
    // === MATERIAL PROPERTY SAMPLING ===
    // Sample base color texture and apply material color factor
    float4 baseColor;
    float2 baseColorUv = applyTextureTransform(
        kBaseColorSlot, selectUv(kBaseColorUvSet, inVert.UV0, inVert.UV1));
    baseColor = maps[kBaseColorSlot].Sample(samplers[kBaseColorSlot], baseColorUv) * material.baseColorFactor;
    // Preserve texture alpha when isolating the color contribution.
    if (!enabled(FEATURE_BASE_COLOR)) baseColor.rgb = material.baseColorFactor.rgb;

    // Sample metallic-roughness texture (metallic=B channel, roughness=G channel)
    float2 metallicRoughnessUv = applyTextureTransform(
        kMetallicRoughnessSlot, selectUv(kMetallicRoughnessUvSet, inVert.UV0, inVert.UV1));
    float2 metallicRoughness = maps[kMetallicRoughnessSlot].Sample(samplers[kMetallicRoughnessSlot], metallicRoughnessUv).bg;
    if (!enabled(FEATURE_METALLIC_ROUGHNESS)) metallicRoughness = float2(1.0);
    float metallic = metallicRoughness.x * material.metallicFactor;
    float roughness = metallicRoughness.y * material.roughnessFactor;

    // Sample ambient occlusion (typically stored in red channel)
    float2 occlusionUv = applyTextureTransform(
        kOcclusionSlot, selectUv(kOcclusionUvSet, inVert.UV0, inVert.UV1));
    float ao = maps[kOcclusionSlot].Sample(samplers[kOcclusionSlot], occlusionUv).r;
    ao = enabled(FEATURE_OCCLUSION) ? lerp(1.0, ao, material.occlusionStrength) : 1.0;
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

    if (!enabled(FEATURE_NORMAL)) N_w = N;
    float3 emission = enabled(FEATURE_EMISSION) ? emissive * material.emissiveFactor.rgb : float3(0.0);

    // Material channels include the glTF factors and active overrides (render::DebugView).
    switch (ubo.debugView) {
        case 1: return baseColor;
        case 2: return float4(N_w * 0.5 + 0.5, baseColor.a);
        case 3: return float4(float3(metallic), baseColor.a);
        case 4: return float4(float3(roughness), baseColor.a);
        case 5: return float4(float3(ao), baseColor.a);
        case 6: return float4(emission, baseColor.a);
    }

    // === PBR MATERIAL SETUP ===
    // Non-metals: low reflectance (~0.04), Metals: colored reflectance from base color
    float3 f0 = float3(0.04, 0.04, 0.04);
    f0 = lerp(f0, baseColor.rgb, metallic);

    float3 worldViewDir = ubo.cameraPos.xyz - inVert.worldPos;
    float3 V = isOrthographic() ? -cameraForward() : normalize(worldViewDir);
    // calculate reflect direction;
    float3 R = reflect(-V, N_w);

    // === clearcoat ===
    float ccFactor = 0.0;
    float3 Ncc = N_w;
    float ccRoughness = material.clearcoatRoughness;
    float3 invF = float3(1.0);

    float3 ccAmbient = float3(0.0);
    if (kHasClearcoat != 0 && enabled(FEATURE_CLEARCOAT)) {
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

        if (!enabled(FEATURE_NORMAL)) Ncc = N;
        float NdotVcc = saturate(dot(Ncc, V));
        float3 coatWeight = ccFactor * integratedBrdf(float3(0.04), NdotVcc, ccRoughness);
        invF = 1.0 - saturate(coatWeight);
        if (enabled(FEATURE_IBL))
            ccAmbient = specularIbl(reflect(-V, Ncc), ccRoughness) * coatWeight * ao;
    }

    // Split-sum IBL. Only non-metals contribute diffuse reflection.
    float3 ambient = float3(0.0);
    if (enabled(FEATURE_IBL)) {
        float NdotV = saturate(dot(N_w, V));
        float3 specWeight = integratedBrdf(f0, NdotV, roughness);
        float3 kD = (1.0 - saturate(specWeight)) * (1.0 - metallic);
        float3 diffuse = diffuseIbl(N_w) * kD * baseColor.rgb;
        float3 specular = specularIbl(R, roughness) * specWeight;
        ambient = (diffuse + specular) * ao * invF;
    }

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
    float3 color = emission * invF + ambient + ccAmbient;
    if (enabled(FEATURE_DIRECT_LIGHT)) color += directLighting(surface);

    return float4(color, baseColor.a);
}
