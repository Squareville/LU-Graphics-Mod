// The replay writes receive weight and an optional octahedral normal.
float4 Control : register(c0);
float4 ViewX : register(c1);
float4 ViewY : register(c2);
float4 ViewZ : register(c3);

float4 CasterDebug() : COLOR0 { return float4(Control.rgb,1); }

struct Outputs { float4 mask : COLOR0; float4 rim : COLOR1; };
Outputs Store(float4 mask, float3 rim) {
    Outputs o;
    o.mask = mask;
    o.rim = float4(rim,1);
    return o;
}
// Explicit black prevents a nearer non-plastic surface inheriting a hidden rim.
Outputs Covered() { return Store(float4(Control.x,0,0,1),0); }
#include "unlit.hlsli"
Outputs CoveredUnlit(float4 tint : COLOR0) {
    return Store(float4(1-UnlitGate(tint.rgb),0,0,1),0);
}
// Stock Flair and Basic shaders multiply the sampled alpha by COLOR0.a.
// The native GREATER_EQUAL 127 test rounds to eight bits before comparing.
sampler2D SurfaceColor : register(s1);
Outputs CoveredUnlitTexture(float2 uv : TEXCOORD0, float4 tint : COLOR0) {
    return CoveredUnlit(tex2D(SurfaceColor,uv)*tint);
}
Outputs CoveredCutout(float2 uv : TEXCOORD0, float4 tint : COLOR0) {
    clip(tex2D(SurfaceColor,uv).a * tint.a - 126.5/255.0);
    return Store(float4(Control.rgb,1),0);
}
float4 Encode(float3 world, float emission) {
    float3 n = float3(dot(world,ViewX.xyz),dot(world,ViewY.xyz),dot(world,ViewZ.xyz));
    float scale = dot(abs(n),float3(1,1,1));
    float2 encoded = scale < 1e-6 ? 0 : n.xy * (n.z > 0 ? -0.5 : 0.5) / max(scale,1e-6) + 0.5;
    return float4(Control.x * (1-saturate(emission)),encoded,1);
}
Outputs CoveredNormal(float3 world : TEXCOORD1) {
    return Store(Encode(world,Control.y),0);
}
Outputs CoveredVertex(float3 world : TEXCOORD1, float4 pigment : TEXCOORD4) {
    return Store(Encode(world,Control.y * pigment.a),0);
}

// Original LU vertex outputs. Only the existing single-sample replay uses MRT.
struct Surface {
    float2 uv : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float facing : TEXCOORD3;
    float4 tint : TEXCOORD4;
    float3 position : TEXCOORD5;
};
float4 Pigment : register(c4);
float4 Fog : register(c5);
sampler2D ColorMap : register(s0);

Outputs Plastic(Surface s, float3 color) {
    float emission = Control.y * lerp(1,s.tint.a,Control.w);
    float4 mask = Encode(s.normal,emission);
    float facing = 1 - saturate(abs(s.facing));
    float rim = 0.8 * (0.1 + 0.9 * pow(facing,3.5));
    float fog = saturate(dot(float4(s.position,1),ViewZ)*Fog.x + Fog.y);
    return Store(mask,color*(rim*Control.z*mask.r*fog));
}
Outputs RimBrick(Surface s) { return Plastic(s,Pigment.rgb); }
Outputs RimVertex(Surface s) { return Plastic(s,s.tint.rgb); }
Outputs RimTexture(Surface s) { return Plastic(s,tex2D(ColorMap,s.uv).rgb); }
Outputs RimTinted(Surface s) { return Plastic(s,tex2D(ColorMap,s.uv).rgb*s.tint.rgb); }
Outputs RimDecal(Surface s) {
    float4 decal = tex2D(ColorMap,s.uv);
    return Plastic(s,lerp(s.tint.rgb,decal.rgb,decal.a));
}

// Reuse the stock skinned/rigid vertex outputs at native sample coverage.
// VPOS is already centered at integer coordinates on D3D9.
float4 FillSun : register(c6); // world direction toward sun, exponent
float4 FillColor : register(c7);
float4 FillScreen : register(c8);
float4 AmbientHighlight(Surface s, float2 pixel : VPOS) : COLOR0 {
    float2 ray = (pixel*FillScreen.xy*2-1)*float2(1,-1)*FillScreen.zw;
    float3 V = -normalize(ViewX.xyz*ray.x + ViewY.xyz*ray.y + ViewZ.xyz);
    float3 L = normalize(FillSun.xyz)*float3(-1,1,-1);
    float3 N = normalize(s.normal);
    float3 H = V+L;
    H *= rsqrt(max(dot(H,H),1e-8));
    float gloss = pow(saturate(dot(N,H)),FillSun.w) * saturate(dot(N,L));
    float fog = saturate(dot(float4(s.position,1),ViewZ)*Fog.x + Fog.y);
    float emission = Control.y * lerp(1,s.tint.a,Control.w);
    // Opposite azimuths converge at the zenith.
    float separation = length(L.xz);
    return float4(FillColor.rgb*gloss*separation*fog*(1-saturate(emission)),0);
}

// LU's darkSampler RGB masks specular. Alpha belongs to the cubemap.
float4 MappedHighlight(Surface s, float2 pixel : VPOS) : COLOR0 {
    return AmbientHighlight(s,pixel)*float4(tex2D(SurfaceColor,s.uv).rgb,1);
}

sampler2D Visibility : register(s0);
sampler2D Coverage : register(s1);
sampler2D Depth : register(s2);
sampler2D RimLight : register(s3);
// The composite uses c1.x for MRT availability after the geometry pass.
float4 CompositeFlags : register(c1);
float SurfaceDepth(float2 uv) {
    float z;
    z = tex2D(Depth,uv).r;
    // Use the nearer side of the pixel footprint for the MSAA depth test.
    // The smaller one-sided slope avoids borrowing depth across silhouettes.
    float2 dx = float2(Control.z,0), dy = float2(0,Control.w);
    float sx = min(abs(tex2D(Depth,uv+dx).r-z),abs(tex2D(Depth,uv-dx).r-z));
    float sy = min(abs(tex2D(Depth,uv+dy).r-z),abs(tex2D(Depth,uv-dy).r-z));
    z = saturate(z - 0.5*(sx+sy));
    return z;
}
float4 SurfaceBounce(float2 uv : TEXCOORD0, out float z : DEPTH) : COLOR0 {
    z = SurfaceDepth(uv);
    float4 filtered = tex2D(Visibility,uv);
    float3 incoming = min(filtered.gba,1-filtered.r);
    return float4(incoming*tex2D(Coverage,uv).r*CompositeFlags.y,0);
}
float4 SurfaceAmbient(float2 uv : TEXCOORD0, out float z : DEPTH) : COLOR0 {
    z = SurfaceDepth(uv);
    float weight = tex2D(Coverage,uv).r;
    float removed = Control.x * weight * (1-tex2D(Visibility,uv).r);
    float3 rim = CompositeFlags.x > 0 ? tex2D(RimLight,uv).rgb : 0;
    if (Control.y == 3) return float4(rim,1);
    if (Control.y == 1) return float4(removed.xxx,1);
    if (Control.y == 2) return float4(0,weight,0,1);
    clip(removed - 0.5/255.0);
    // Reverse subtract produces scene*(1-removed) - rim*removed.
    return float4(rim*removed,removed);
}
