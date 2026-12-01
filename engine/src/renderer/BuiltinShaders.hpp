#pragma once

#include <string_view>

namespace agi::shaders {

inline constexpr std::string_view kShadowDepthHlsl = R"HLSL(
cbuffer PerFrameCB : register(b0)
{
    row_major float4x4 uViewProj;
    row_major float4x4 uLightViewProj;
    float3 uCameraPos;          float uAmbientIntensity;
    float3 uDirLightDir;        float uDirLightIntensity;
    float3 uDirLightColor;      float uShadowsEnabled;
    float3 uPointLightPos;      float uPointLightRange;
    float3 uPointLightColor;    float uPointLightIntensity;
    float3 uSkyColor;           float uFogStart;
    float3 uGroundColor;        float uFogEnd;
    float3 uFogColor;           float uShadowTexelSize;
};

cbuffer PerObjectCB : register(b1)
{
    row_major float4x4 uWorld;
    row_major float4x4 uNormalMatrix;
    float4 uBaseColor;
    float2 uUvScale;
    float  uSpecularStrength;
    float  uShininess;
};

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float4 color    : COLOR0;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
};

Texture2D    tAlbedo : register(t0);
SamplerState sLinear : register(s0);

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(uWorld, float4(input.position, 1.0f));
    output.position = mul(uLightViewProj, worldPos);
    output.uv       = input.uv * uUvScale;
    return output;
}

// Cut-out casters: the holes of a leaf or a lock of hair let the light through.
void PSCutout(VSOutput input)
{
    clip(tAlbedo.Sample(sLinear, input.uv).a * uBaseColor.a - 0.5f);
}
)HLSL";

inline constexpr std::string_view kLitForwardHlsl = R"HLSL(
cbuffer PerFrameCB : register(b0)
{
    row_major float4x4 uViewProj;
    row_major float4x4 uLightViewProj;
    float3 uCameraPos;          float uAmbientIntensity;
    float3 uDirLightDir;        float uDirLightIntensity;
    float3 uDirLightColor;      float uShadowsEnabled;
    float3 uPointLightPos;      float uPointLightRange;
    float3 uPointLightColor;    float uPointLightIntensity;
    float3 uSkyColor;           float uFogStart;
    float3 uGroundColor;        float uFogEnd;
    float3 uFogColor;           float uShadowTexelSize;
};

cbuffer PerObjectCB : register(b1)
{
    row_major float4x4 uWorld;
    row_major float4x4 uNormalMatrix;
    float4 uBaseColor;
    float2 uUvScale;
    float  uSpecularStrength;
    float  uShininess;
};

Texture2D              tAlbedo    : register(t0);
Texture2D<float>       tShadowMap : register(t1);
SamplerState           sLinear    : register(s0);
SamplerComparisonState sShadowCmp : register(s1);

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float4 color    : COLOR0;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
    float4 color    : COLOR0;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    float4 worldPos = mul(uWorld, float4(input.position, 1.0f));
    output.position = mul(uViewProj, worldPos);
    output.worldPos = worldPos.xyz;
    output.normal   = normalize(mul((float3x3)uNormalMatrix, input.normal));
    output.uv       = input.uv * uUvScale;
    output.color    = input.color;
    return output;
}

float3 srgbToLinear(float3 c)
{
    return pow(max(c, 0.0f), 2.2f);
}

float3 linearToSrgb(float3 c)
{
    return pow(saturate(c), 1.0f / 2.2f);
}

float3 acesToneMap(float3 x)
{
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float computeShadowFactor(float3 worldPos, float3 N, float3 L)
{
    if (uShadowsEnabled < 0.5f)
    {
        return 1.0f;
    }

    // The light is orthographic: rows 0 and 2 of its matrix are unit axes
    // scaled by 2 / width and 1 / depth range. Every bias below is a length
    // in the world, so it stays the same whatever range a scene gives the
    // light (a constant in depth units was 8 cm in one scene and 25 cm in
    // another, enough to detach every shadow from its caster).
    float texelWorld    = 2.0f * uShadowTexelSize / length(uLightViewProj[0].xyz);
    float depthPerMetre = length(uLightViewProj[2].xyz);

    // Normal offset: one texel, up to three on surfaces at a grazing angle
    float3 biasedWorldPos = worldPos + N * (texelWorld * (1.0f + 2.0f * (1.0f - saturate(dot(N, L)))));

    float4 lightClip = mul(uLightViewProj, float4(biasedWorldPos, 1.0f));
    float3 proj = lightClip.xyz / lightClip.w;

    float2 shadowUV = float2(proj.x * 0.5f + 0.5f, -proj.y * 0.5f + 0.5f);
    if (shadowUV.x < 0.0f || shadowUV.x > 1.0f ||
        shadowUV.y < 0.0f || shadowUV.y > 1.0f ||
        proj.z < 0.0f || proj.z > 1.0f)
    {
        return 1.0f;
    }

    float compareDepth = proj.z - 0.5f * texelWorld * depthPerMetre;

    // 3x3 Percentage-Closer Filtering (PCF)
    float shadowSum = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 offset = float2((float)x, (float)y) * uShadowTexelSize;
            shadowSum += tShadowMap.SampleCmpLevelZero(sShadowCmp, shadowUV + offset, compareDepth);
        }
    }

    // Shadows end where the map ends: fade over its last tenth instead of
    // cutting them along a line that follows the player.
    float2 fromCentre = abs(shadowUV - 0.5f) * 2.0f;
    float fade = saturate((1.0f - max(fromCentre.x, fromCentre.y)) * 10.0f);
    return lerp(1.0f, shadowSum / 9.0f, fade);
}
float4 shadeLit(PSInput input, float3 N, float4 texSample)
{
    float3 V = normalize(uCameraPos - input.worldPos);

    float3 albedo = srgbToLinear(texSample.rgb * uBaseColor.rgb * input.color.rgb);

    // 1. Hemisphere Sky/Ground Ambient
    float hemi = N.y * 0.5f + 0.5f;
    float3 ambientIrradiance = lerp(srgbToLinear(uGroundColor), srgbToLinear(uSkyColor), hemi) * uAmbientIntensity;
    float3 lighting = albedo * ambientIrradiance;

    // 2. Directional Sun Light + PCF Soft Shadows
    float3 Ldir = normalize(-uDirLightDir);
    float NdotL = max(dot(N, Ldir), 0.0f);
    if (NdotL > 0.0f)
    {
        float shadow = computeShadowFactor(input.worldPos, N, Ldir);
        float3 H = normalize(Ldir + V);
        float spec = pow(max(dot(N, H), 0.0f), max(uShininess, 1.0f)) * uSpecularStrength;

        float3 radiance = srgbToLinear(uDirLightColor) * uDirLightIntensity * shadow;
        lighting += (albedo * NdotL + spec * NdotL) * radiance;
    }

    // 3. Dynamic Point Light (Smooth physically-inspired range attenuation)
    if (uPointLightIntensity > 0.001f && uPointLightRange > 0.01f)
    {
        float3 toLight = uPointLightPos - input.worldPos;
        float dist = length(toLight);
        if (dist < uPointLightRange)
        {
            float3 Lpt = toLight / max(dist, 1.0e-4f);
            float ndlPt = max(dot(N, Lpt), 0.0f);

            float distRatio = dist / uPointLightRange;
            float window = saturate(1.0f - distRatio * distRatio * distRatio * distRatio);
            float attenuation = (window * window) / (dist * dist + 1.0f);

            float3 Hpt = normalize(Lpt + V);
            float specPt = pow(max(dot(N, Hpt), 0.0f), max(uShininess, 1.0f)) * uSpecularStrength;

            float3 ptRadiance = srgbToLinear(uPointLightColor) * uPointLightIntensity * attenuation;
            lighting += (albedo * ndlPt + specPt * ndlPt) * ptRadiance;
        }
    }

    // 4. Atmospheric Distance Fog (in linear space)
    float viewDist = length(uCameraPos - input.worldPos);
    float fogFactor = smoothstep(uFogStart, uFogEnd, viewDist);
    float3 fogLinear = srgbToLinear(uFogColor);
    lighting = lerp(lighting, fogLinear, fogFactor);

    // 5. ACES Filmic Tone Mapping & Linear -> sRGB Gamma Correction
    float3 mapped = acesToneMap(lighting);
    float3 finalSrgb = linearToSrgb(mapped);

    return float4(finalSrgb, uBaseColor.a * texSample.a);
}

float4 PSMain(PSInput input) : SV_Target
{
    return shadeLit(input, normalize(input.normal), tAlbedo.Sample(sLinear, input.uv));
}

// Cut-out materials (hair, leaves, cloth edges): drawn from both sides by
// their own pipeline state; what the texture leaves transparent is not drawn
// (no blending, so no sorting). The back of a face is lit as its front.
float4 PSMainCutout(PSInput input, bool isFront : SV_IsFrontFace) : SV_Target
{
    float4 texSample = tAlbedo.Sample(sLinear, input.uv);
    clip(texSample.a * uBaseColor.a - 0.5f);
    float3 N = normalize(input.normal);
    return shadeLit(input, isFront ? N : -N, texSample);
}
)HLSL";

// Embedded copy of shaders/Skinning.hlsl (AGI Motion GPU skinning).
inline constexpr std::string_view kSkinningHlsl = R"HLSL(
// AGI Motion: linear blend skinning, one thread per vertex.
// Same arithmetic as motion::skinVertex (the scalar CPU oracle): the four
// weighted palette rows are summed in order, the position is the blended
// affine matrix times the bind position, the normal is cofactor(M) * n
// normalised (a degenerate blend keeps the bind normal). The output keeps
// the engine's 48-byte Vertex layout, so the shadow and lit shaders read it
// unchanged.

cbuffer SkinConstants : register(b0)
{
    uint gVertexCount;
    uint gJointCount;
};

ByteAddressBuffer   gBindVertices : register(t0); // 48 B: position, normal, uv, colour
ByteAddressBuffer   gInfluences   : register(t1); // 24 B: 4 x u16 joints, 4 x f32 weights
ByteAddressBuffer   gPalette      : register(t2); // 48 B per joint: three rows of float4
RWByteAddressBuffer gOutput       : register(u0); // 48 B per vertex

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint v = id.x;
    if (v >= gVertexCount) return;

    const uint vb = v * 48u;
    const float3 p = asfloat(gBindVertices.Load3(vb));
    const float3 n = asfloat(gBindVertices.Load3(vb + 12u));
    const uint4 uvColour = gBindVertices.Load4(vb + 24u);
    const uint2 colourZw = gBindVertices.Load2(vb + 40u);

    const uint ib = v * 24u;
    const uint2 packed = gInfluences.Load2(ib);
    const float4 w = asfloat(gInfluences.Load4(ib + 8u));
    const uint joints[4] = { packed.x & 0xFFFFu, packed.x >> 16u, packed.y & 0xFFFFu, packed.y >> 16u };

    float4 r0 = 0.0f, r1 = 0.0f, r2 = 0.0f;
    [unroll] for (uint i = 0u; i < 4u; ++i)
    {
        const uint pb = min(joints[i], gJointCount - 1u) * 48u;
        r0 += w[i] * asfloat(gPalette.Load4(pb));
        r1 += w[i] * asfloat(gPalette.Load4(pb + 16u));
        r2 += w[i] * asfloat(gPalette.Load4(pb + 32u));
    }

    const float3 sp = float3(r0.x * p.x + r0.y * p.y + r0.z * p.z + r0.w,
                             r1.x * p.x + r1.y * p.y + r1.z * p.z + r1.w,
                             r2.x * p.x + r2.y * p.y + r2.z * p.z + r2.w);

    const float3 c0 = float3(r0.x, r1.x, r2.x);
    const float3 c1 = float3(r0.y, r1.y, r2.y);
    const float3 c2 = float3(r0.z, r1.z, r2.z);
    float3 sn = cross(c1, c2) * n.x + cross(c2, c0) * n.y + cross(c0, c1) * n.z;
    const float len2 = dot(sn, sn);
    sn = (len2 > 1.0e-30f && len2 <= 3.0e38f) ? sn * (1.0f / sqrt(len2)) : n;

    gOutput.Store3(vb, asuint(sp));
    gOutput.Store3(vb + 12u, asuint(sn));
    gOutput.Store4(vb + 24u, uvColour);
    gOutput.Store2(vb + 40u, colourZw);
}
)HLSL";

} // namespace agi::shaders
