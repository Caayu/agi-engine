#pragma once
namespace agi::ui { inline constexpr char kUiShader[] = R"UI(
cbuffer Screen : register(b0) { float2 inverseSize; };
Texture2D atlas : register(t0);
SamplerState linearClamp : register(s0);
struct Input { float2 position : POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
struct Output { float4 position : SV_POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
Output VSMain(Input i) {
    Output o;
    o.position = float4(i.position * inverseSize * float2(2,-2) + float2(-1,1), 0, 1);
    o.uv = i.uv; o.color = i.color; return o;
}
float4 PSMain(Output i) : SV_TARGET { return atlas.Sample(linearClamp, i.uv) * i.color; }
)UI"; }