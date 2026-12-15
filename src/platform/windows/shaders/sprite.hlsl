// Every sprite instance is one quad. The vertex shader places the sprite's view box through the instance's 2x3
// matrix; the pixel shader samples the atlas (premultiplied alpha) and applies the tint. Additive instances write
// zero alpha, so with ONE / INV_SRC_ALPHA blending they add light without covering what is behind.

cbuffer Screen : register(b0) {
    float2 to_ndc; // 2 / width, 2 / height
    float2 pad;
};

struct Instance {
    float4 m_abcd : M0;   // matrix a, b, c, d
    float4 m_ef : M1;     // matrix e, f; z = 1 if additive
    float4 local : LOCAL; // the sprite's view box: x, y, width, height
    float4 uv : UV;       // the atlas rectangle: u, v, width, height
    float4 tint : TINT;
};

struct Pixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 tint : COLOR0;
    float additive : TEXCOORD1;
};

Pixel vs_main(Instance n, uint vertex : SV_VertexID) {
    const float2 corner = float2(vertex & 1, vertex >> 1);
    const float2 p = n.local.xy + corner * n.local.zw;
    const float2 s = float2(n.m_abcd.x * p.x + n.m_abcd.z * p.y + n.m_ef.x,
                            n.m_abcd.y * p.x + n.m_abcd.w * p.y + n.m_ef.y);
    Pixel o;
    o.position = float4(s.x * to_ndc.x - 1, 1 - s.y * to_ndc.y, 0, 1);
    o.uv = n.uv.xy + corner * n.uv.zw;
    o.tint = n.tint;
    o.additive = n.m_ef.z;
    return o;
}

Texture2D atlas : register(t0);
SamplerState linear_clamp : register(s0);

float4 ps_main(Pixel i) : SV_Target {
    float4 c = atlas.Sample(linear_clamp, i.uv);
    c.rgb *= i.tint.rgb;
    c *= i.tint.a;
    c.a *= 1 - i.additive;
    return c;
}
