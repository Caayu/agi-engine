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
