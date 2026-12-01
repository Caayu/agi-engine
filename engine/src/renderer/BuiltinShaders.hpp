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
    float4 uFogHeight;
    float4 uWind;
    float4 uLightCount;
    float4 uLights[16];
    float4 uZones[8];
};

cbuffer PerObjectCB : register(b1)
{
    row_major float4x4 uWorld;
    row_major float4x4 uNormalMatrix;
    float4 uBaseColor;
    float2 uUvScale;
    float  uSpecularStrength;
    float  uShininess;
    float4 uShading;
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

// The same wind as LitForward: a shadow moves with the leaf that casts it.
float3 windOffset(float reach, float3 worldPos)
{
    if (uShading.y <= 0.0f)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    float phase  = dot(worldPos.xz, float2(0.071f, 0.053f));
    float t      = uWind.x;
    float gust   = 0.55f + 0.45f * sin(t * 0.41f + phase * 0.7f);
    float sway   = sin(t * 1.3f + phase) * 0.6f + sin(t * 2.1f + phase * 1.7f) * 0.25f;
    float flutter = sin(t * 6.3f + worldPos.x * 2.9f + worldPos.z * 2.3f) * 0.12f;
    float amount = uShading.y * uWind.y * reach * (sway * gust + flutter);
    float2 dir   = uWind.zw;
    return float3(dir.x * amount, -abs(amount) * 0.15f, dir.y * amount);
}

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(uWorld, float4(input.position, 1.0f));
    worldPos.xyz += windOffset(input.color.a * 20.0f, worldPos.xyz);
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
    // Northern Valley: height fog (density 1/m, falloff 1/m, base height m, sun scatter 0..1)
    float4 uFogHeight;
    // time (s), sway gain, wind direction (x, z)
    float4 uWind;
    // x: number of extra point lights in uLights (pairs: position + range, colour + intensity),
    // y: number of ambient zones in uZones (pairs: min + factor, max + soft edge)
    float4 uLightCount;
    float4 uLights[16];
    float4 uZones[8];
};

cbuffer PerObjectCB : register(b1)
{
    row_major float4x4 uWorld;
    row_major float4x4 uNormalMatrix;
    float4 uBaseColor;
    float2 uUvScale;
    float  uSpecularStrength;
    float  uShininess;
    // x: shading (0 lit, 1 unlit, 2 sky, 3 terrain splat, 4 foliage), y: wind sway, z: emissive gain, w: macro tiling
    float4 uShading;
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

// Wind: what is far from the root of a plant (up its stem, out along a branch)
// moves, the root does not. How far: the vertex colour alpha, in units of 20 m
// (vegetation is merged into meshes per block of ground, so the model origin is not the root). A slow sway in the wind's direction with gusts that
// travel across the ground, and a quick flutter.
float3 windOffset(float reach, float3 worldPos)
{
    if (uShading.y <= 0.0f)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    float phase  = dot(worldPos.xz, float2(0.071f, 0.053f));
    float t      = uWind.x;
    float gust   = 0.55f + 0.45f * sin(t * 0.41f + phase * 0.7f);
    float sway   = sin(t * 1.3f + phase) * 0.6f + sin(t * 2.1f + phase * 1.7f) * 0.25f;
    float flutter = sin(t * 6.3f + worldPos.x * 2.9f + worldPos.z * 2.3f) * 0.12f;
    float amount = uShading.y * uWind.y * reach * (sway * gust + flutter);
    float2 dir   = uWind.zw;
    return float3(dir.x * amount, -abs(amount) * 0.15f, dir.y * amount);
}

PSInput VSMain(VSInput input)
{
    PSInput output;
    float4 worldPos = mul(uWorld, float4(input.position, 1.0f));
    worldPos.xyz += windOffset(input.color.a * 20.0f, worldPos.xyz);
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

float3 pointLightContribution(float3 P, float3 N, float3 V, float3 albedo, float3 lightPos, float range, float3 colour, float intensity)
{
    float3 toLight = lightPos - P;
    float dist = length(toLight);
    if (intensity <= 0.001f || range <= 0.01f || dist >= range)
    {
        return float3(0.0f, 0.0f, 0.0f);
    }
    float3 Lpt = toLight / max(dist, 1.0e-4f);
    float ndlPt = max(dot(N, Lpt), 0.0f);

    float distRatio = dist / range;
    float window = saturate(1.0f - distRatio * distRatio * distRatio * distRatio);
    float attenuation = (window * window) / (dist * dist + 1.0f);

    float3 Hpt = normalize(Lpt + V);
    float specPt = pow(max(dot(N, Hpt), 0.0f), max(uShininess, 1.0f)) * uSpecularStrength;

    float3 ptRadiance = srgbToLinear(colour) * intensity * attenuation;
    return (albedo * ndlPt + specPt * ndlPt) * ptRadiance;
}

// Distance fog of the scene and, when the scene asks for it, fog that lies in
// the low ground (exponential in height, integrated along the view ray), lit
// warmer towards the sun.
float3 applyFog(float3 lighting, float3 worldPos)
{
    float3 toPoint = worldPos - uCameraPos;
    float viewDist = length(toPoint);
    float fogFactor = smoothstep(uFogStart, uFogEnd, viewDist);
    if (uFogHeight.x > 0.0f)
    {
        float falloff = max(uFogHeight.y, 1.0e-4f);
        float t       = falloff * toPoint.y;
        float shape   = abs(t) > 1.0e-4f ? (1.0f - exp(-t)) / t : 1.0f;
        float amount  = uFogHeight.x * exp(-falloff * (uCameraPos.y - uFogHeight.z)) * viewDist * shape;
        float heightFog = 1.0f - exp(-max(amount, 0.0f));
        fogFactor = 1.0f - (1.0f - fogFactor) * (1.0f - heightFog);
    }
    float3 fogLinear = srgbToLinear(uFogColor);
    if (uFogHeight.w > 0.0f && viewDist > 1.0e-3f)
    {
        float sunward = pow(saturate(dot(toPoint / viewDist, normalize(-uDirLightDir))), 6.0f);
        fogLinear = lerp(fogLinear, fogLinear * 0.5f + srgbToLinear(uDirLightColor) * 0.75f, sunward * uFogHeight.w);
    }
    return lerp(lighting, fogLinear, fogFactor);
}

float4 shadeLit(PSInput input, float3 N, float4 texSample, float3 albedoSrgb)
{
    float3 V = normalize(uCameraPos - input.worldPos);

    float3 albedo = srgbToLinear(albedoSrgb);

    // 1. Hemisphere Sky/Ground Ambient
    float hemi = N.y * 0.5f + 0.5f;
    float3 ambientIrradiance = lerp(srgbToLinear(uGroundColor), srgbToLinear(uSkyColor), hemi) * uAmbientIntensity;
    // Under a roof the sky is not seen: inside an ambient zone its light is scaled down.
    int zones = (int)uLightCount.y;
    for (int z = 0; z < zones; ++z)
    {
        float4 lo = uZones[z * 2];
        float4 hi = uZones[z * 2 + 1];
        float3 outside = max(max(lo.xyz - input.worldPos, input.worldPos - hi.xyz), 0.0f);
        float inside = 1.0f - saturate(max(max(outside.x, outside.y), outside.z) / max(hi.w, 1.0e-3f));
        ambientIrradiance *= lerp(1.0f, lo.w, inside);
    }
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

    // 3. Point lights: the scene's own and the extra ones (hearths, candles, lanterns)
    lighting += pointLightContribution(input.worldPos, N, V, albedo, uPointLightPos, uPointLightRange, uPointLightColor, uPointLightIntensity);
    int count = (int)uLightCount.x;
    for (int i = 0; i < count; ++i)
    {
        float4 a = uLights[i * 2];
        float4 b = uLights[i * 2 + 1];
        lighting += pointLightContribution(input.worldPos, N, V, albedo, a.xyz, a.w, b.xyz, b.w);
    }

    // 4. Atmospheric fog (in linear space)
    lighting = applyFog(lighting, input.worldPos);

    // 5. ACES Filmic Tone Mapping & Linear -> sRGB Gamma Correction
    float3 mapped = acesToneMap(lighting);
    float3 finalSrgb = linearToSrgb(mapped);

    return float4(finalSrgb, uBaseColor.a * texSample.a);
}

// Terrain: the texture is a 2 x 2 atlas of four ground layers that tile
// (each tile carries a border of its own wrap), mixed by the vertex colour.
// Each layer is also read at a larger scale to break its repetition.
float3 splatLayer(float2 uv, float2 tile)
{
    const float border = 1.0f / 16.0f; // of a quadrant, on each side
    const float span   = 0.5f * (1.0f - 2.0f * border);
    float2 inner = tile * 0.5f + 0.5f * border + frac(uv) * span;
    return tAlbedo.SampleGrad(sLinear, inner, ddx(uv) * span, ddy(uv) * span).rgb;
}

float3 splatAlbedo(float2 uv, float4 w)
{
    float macro = max(uShading.w, 0.01f);
    float total = max(w.x + w.y + w.z + w.w, 1.0e-3f);
    w /= total;
    float3 c = float3(0.0f, 0.0f, 0.0f);
    float2 tiles[4] = { float2(0.0f, 0.0f), float2(1.0f, 0.0f), float2(0.0f, 1.0f), float2(1.0f, 1.0f) };
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        if (w[i] > 0.002f)
        {
            float3 nearCol = splatLayer(uv, tiles[i]);
            float3 farCol  = splatLayer(uv * macro + float2(0.37f, 0.61f), tiles[i]);
            c += w[i] * lerp(nearCol, farCol, 0.4f);
        }
    }
    return c;
}

float4 PSMain(PSInput input) : SV_Target
{
    int mode = (int)(uShading.x + 0.5f);
    if (mode == 2)
    {
        // Sky: the picture as it is, melting into the fog at the horizon.
        float4 skyTex = tAlbedo.Sample(sLinear, input.uv);
        float3 dir = normalize(input.worldPos - uCameraPos);
        float horizon = saturate((dir.y + 0.015f) / 0.16f);
        float3 sky = skyTex.rgb * uBaseColor.rgb * uShading.z;
        return float4(lerp(uFogColor, sky, horizon * horizon * (3.0f - 2.0f * horizon)), 1.0f);
    }
    float4 texSample = tAlbedo.Sample(sLinear, input.uv);
    if (mode == 1)
    {
        // Unlit: flame, glowing rune. Its own colour, still seen through the fog.
        float3 emitted = srgbToLinear(texSample.rgb * uBaseColor.rgb * input.color.rgb) * uShading.z;
        float3 fogged = applyFog(emitted, input.worldPos);
        return float4(linearToSrgb(acesToneMap(fogged)), uBaseColor.a * texSample.a);
    }
    if (mode == 3)
    {
        float3 ground = splatAlbedo(input.uv, input.color) * uBaseColor.rgb;
        return shadeLit(input, normalize(input.normal), float4(ground, 1.0f), ground);
    }
    return shadeLit(input, normalize(input.normal), texSample, texSample.rgb * uBaseColor.rgb * input.color.rgb);
}

// Cut-out materials (hair, leaves, cloth edges): drawn from both sides by
// their own pipeline state; what the texture leaves transparent is not drawn
// (no blending, so no sorting). The back of a face is lit as its front.
float4 PSMainCutout(PSInput input, bool isFront : SV_IsFrontFace) : SV_Target
{
    float4 texSample = tAlbedo.Sample(sLinear, input.uv);
    clip(texSample.a * uBaseColor.a - 0.5f);
    float3 N = normalize(input.normal);
    // Foliage cards carry normals of the volume they stand for (out from the trunk, up from the
    // ground): both of their sides are lit by that normal.
    bool foliage = (int)(uShading.x + 0.5f) == 4;
    return shadeLit(input, (isFront || foliage) ? N : -N, texSample, texSample.rgb * uBaseColor.rgb * input.color.rgb);
}
)HLSL";

} // namespace agi::shaders
