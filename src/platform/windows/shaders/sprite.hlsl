// Every instance is a strip of 8 rows (18 vertices). A plain sprite is a flat strip; a bend-strip waves the sprite
// before its 2x3 matrix; a curve lays the sprite's texture along a cubic Bezier. The pixel shader samples the atlas
// (premultiplied alpha) and applies the tint. Additive instances write zero alpha, so with ONE / INV_SRC_ALPHA
// blending they add light without covering what is behind.

cbuffer Screen : register(b0) {
    float2 to_ndc; // 2 / width, 2 / height
    float2 pad;
};

static const float rows = 8;
static const float pi = 3.14159265;

struct Instance {
    float4 m_abcd : M0;   // matrix a, b, c, d
    float4 m_ef : M1;     // matrix e, f; z = 1 if additive; w = kind: 0 sprite, 1 bend along y, 2 bend along x, 3 curve
    float4 local : LOCAL; // the sprite's view box: x, y, width, height
    float4 uv : UV;       // the atlas rectangle: u, v, width, height
    float4 tint : TINT;
    float4 shape0 : SHAPE0; // bend: amplitude, waves, phase, reach. curve: x0, y0, x1, y1
    float4 shape1 : SHAPE1; // curve: x2, y2, x3, y3
};

struct Pixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float4 tint : COLOR0;
    float additive : TEXCOORD1;
};

float2 apply(Instance n, float2 p) {
    return float2(n.m_abcd.x * p.x + n.m_abcd.z * p.y + n.m_ef.x, n.m_abcd.y * p.x + n.m_abcd.w * p.y + n.m_ef.y);
}

float bend(float4 b, float along) {
    const float t = min(1, abs(along) / max(b.w, 0.001));
    return b.x * t * t * sin(2 * pi * (b.y * t - b.z));
}

Pixel vs_main(Instance n, uint vertex : SV_VertexID) {
    const float row = (vertex >> 1) / rows; // 0 .. 1 along the strip
    const float side = vertex & 1;          // 0 or 1 across it
    const uint kind = (uint)n.m_ef.w;
    float2 s;
    float2 corner;
    if (kind == 3) {
        // Curve: a Bezier point, pushed out across the curve by half the strip's thickness (in screen pixels).
        const float2 p0 = n.shape0.xy, p1 = n.shape0.zw, p2 = n.shape1.xy, p3 = n.shape1.zw;
        const float t = row, u = 1 - t;
        const float2 p = u * u * u * p0 + 3 * u * u * t * p1 + 3 * u * t * t * p2 + t * t * t * p3;
        const float2 d = 3 * u * u * (p1 - p0) + 6 * u * t * (p2 - p1) + 3 * t * t * (p3 - p2);
        const float2 sd = float2(n.m_abcd.x * d.x + n.m_abcd.z * d.y, n.m_abcd.y * d.x + n.m_abcd.w * d.y);
        const float2 normal = normalize(float2(-sd.y, sd.x) + 1e-6);
        const float scale = sqrt(abs(n.m_abcd.x * n.m_abcd.w - n.m_abcd.y * n.m_abcd.z));
        s = apply(n, p) + normal * (side - 0.5) * n.local.w * scale;
        corner = float2(t, side);
    } else {
        // Sprite or bend-strip: rows run along y (or along x for kind 2).
        corner = kind == 2 ? float2(row, side) : float2(side, row);
        float2 p = n.local.xy + corner * n.local.zw;
        if (kind == 1) p.x += bend(n.shape0, p.y);
        if (kind == 2) p.y += bend(n.shape0, p.x);
        s = apply(n, p);
    }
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
