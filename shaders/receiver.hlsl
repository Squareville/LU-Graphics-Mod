// One filtered occlusion value per pixel, applied to the native samples
// owned by each visible receiver. LU's original vertex shader supplies n.
sampler2D Occlusion : register(s0);
float4 Control : register(c0);
float4 Screen : register(c1); // inverse dimensions, inverse projection scale
float4 Sun : register(c2); // view space, strength
float3 ViewX : register(c3);
float3 ViewY : register(c4);
float3 ViewZ : register(c5);

float4 shade(float2 pixel, float3 world, float emission) {
    float2 uv=(pixel+.5)*Screen.xy;
    float incidence=1;
    float3 n=float3(dot(world,ViewX),dot(world,ViewY),dot(world,ViewZ));
    if (dot(n,n)>0) {
        n=normalize(n);
        float3 ray=float3((uv*2-1-Screen.xy)*float2(1,-1)*Screen.zw,1);
        if (dot(n,ray)>0) n=-n;
        incidence=saturate(dot(n,Sun.xyz));
    }
    float amount=tex2D(Occlusion,uv).r*Sun.w*incidence*(1-saturate(emission));
    return float4(0,0,0,amount);
}
sampler2D SurfaceColor : register(s1);
float4 ReceiverCutout(float2 pixel : VPOS, float2 uv : TEXCOORD0, float4 tint : COLOR0) : COLOR0 {
    clip(tex2D(SurfaceColor,uv).a * tint.a - 126.5/255.0);
    return shade(pixel,0,0);
}
#include "unlit.hlsli"
float4 ReceiverUnlit(float2 pixel : VPOS, float4 tint : COLOR0) : COLOR0 {
    return shade(pixel,0,UnlitGate(tint.rgb));
}
float4 ReceiverUnlitTexture(float2 pixel : VPOS, float2 uv : TEXCOORD0, float4 tint : COLOR0) : COLOR0 {
    return ReceiverUnlit(pixel,tex2D(SurfaceColor,uv)*tint);
}
float4 ReceiverPlain(float2 pixel : VPOS) : COLOR0 {
    return shade(pixel,0,0);
}
float4 ReceiverNormal(float2 pixel : VPOS, float3 n : TEXCOORD1) : COLOR0 {
    return shade(pixel,n,Control.y);
}
float4 ReceiverVertex(float2 pixel : VPOS, float3 n : TEXCOORD1, float4 pigment : TEXCOORD4) : COLOR0 {
    return shade(pixel,n,Control.y*pigment.a);
}
