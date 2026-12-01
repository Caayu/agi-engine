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
