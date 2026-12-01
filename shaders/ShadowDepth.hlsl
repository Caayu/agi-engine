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
