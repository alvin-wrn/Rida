// Every element of the interface is an instance of this quad.
// Compiled into ui_shader.h by tools/shaderc.c.

cbuffer View : register(b0) { float2 inv_size; float2 pad; };
Texture2D tex : register(t0);
SamplerState smp : register(s0);

struct In {
    float4 dst : DST;
    float4 uv : UV;
    float4 clip : CLIP;
    float4 color : COLOR;
    float3 shape : SHAPE; // kind, radius, blur
    uint id : SV_VertexID;
};

struct Mid {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float2 local : TEXCOORD1; // from the centre
    nointerpolation float2 half_size : TEXCOORD2;
    nointerpolation float4 clip : TEXCOORD3;
    nointerpolation float4 color : TEXCOORD4;
    nointerpolation float3 shape : TEXCOORD5;
};

Mid vs(In i) {
    Mid o;
    float2 c = float2(i.id & 1, i.id >> 1);
    float grow = i.shape.x > 2.5 ? i.shape.z : 0;
    float2 p = i.dst.xy - grow + c * (i.dst.zw + 2 * grow);
    o.pos = float4(p.x * inv_size.x * 2 - 1, 1 - p.y * inv_size.y * 2, 0, 1);
    o.uv = lerp(i.uv.xy, i.uv.zw, c);
    o.half_size = i.dst.zw * 0.5;
    o.local = p - i.dst.xy - o.half_size;
    o.clip = i.clip;
    o.color = i.color;
    o.shape = i.shape;
    return o;
}

float box(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0) + length(max(q, 0)) - r;
}

float4 ps(Mid i) : SV_Target {
    float2 p = i.pos.xy;
    if (p.x < i.clip.x || p.y < i.clip.y || p.x > i.clip.z || p.y > i.clip.w) discard;
    float4 col = i.color;
    if (i.shape.x > 0.5 && i.shape.x < 1.5) {
        col.a *= tex.Sample(smp, i.uv).r;
        return float4(col.rgb * col.a, col.a);
    }
    float d = box(i.local, i.half_size, i.shape.y);
    if (i.shape.x > 2.5) {
        col.a *= 1 - smoothstep(-i.shape.z, i.shape.z, d);
        return float4(col.rgb * col.a, col.a);
    }
    float cover = i.shape.y > 0 ? saturate(0.5 - d) : 1;
    if (i.shape.x > 1.5) return tex.Sample(smp, i.uv) * (col.a * cover);
    col.a *= cover;
    return float4(col.rgb * col.a, col.a);
}
