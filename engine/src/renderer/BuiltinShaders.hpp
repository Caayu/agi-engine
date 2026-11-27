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
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(uWorld, float4(input.position, 1.0f));
    output.position = mul(uLightViewProj, worldPos);
    return output;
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

    float slopeBias = (1.0f - saturate(dot(N, L))) * 0.03f;
    float3 biasedWorldPos = worldPos + N * (0.015f + slopeBias);

    float4 lightClip = mul(uLightViewProj, float4(biasedWorldPos, 1.0f));
    float3 proj = lightClip.xyz / lightClip.w;

    float2 shadowUV = float2(proj.x * 0.5f + 0.5f, -proj.y * 0.5f + 0.5f);
    if (shadowUV.x < 0.0f || shadowUV.x > 1.0f ||
        shadowUV.y < 0.0f || shadowUV.y > 1.0f ||
        proj.z < 0.0f || proj.z > 1.0f)
    {
        return 1.0f;
    }

    float compareDepth = proj.z - 0.0012f;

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

    return shadowSum / 9.0f;
}

float4 PSMain(PSInput input) : SV_Target
{
    float3 N = normalize(input.normal);
    float3 V = normalize(uCameraPos - input.worldPos);

    float4 texSample = tAlbedo.Sample(sLinear, input.uv);
    float3 albedo = srgbToLinear(texSample.rgb * uBaseColor.rgb * input.color.rgb);

    float hemi = N.y * 0.5f + 0.5f;
    float3 ambientIrradiance = lerp(srgbToLinear(uGroundColor), srgbToLinear(uSkyColor), hemi) * uAmbientIntensity;
    float3 lighting = albedo * ambientIrradiance;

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

    float viewDist = length(uCameraPos - input.worldPos);
    float fogFactor = smoothstep(uFogStart, uFogEnd, viewDist);
    float3 fogLinear = srgbToLinear(uFogColor);
    lighting = lerp(lighting, fogLinear, fogFactor);

    float3 mapped = acesToneMap(lighting);
    float3 finalSrgb = linearToSrgb(mapped);

    return float4(finalSrgb, uBaseColor.a * texSample.a);
}
)HLSL";

} // namespace agi::shaders
