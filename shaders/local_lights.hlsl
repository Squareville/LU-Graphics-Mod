// Additive, depth-equal replay on opaque world geometry.
float4 Control : register(c0);
float4 AxisX : register(c1);
float4 AxisY : register(c2);
float4 AxisZ : register(c3);
float4 Pigment : register(c4);
float4 Material : register(c5); // fog slope, intercept, specular strength, exponent
float4 Source : register(c6);   // view-space position and inverse squared range
float4 Power : register(c7);    // color times intensity, squared source radius
float4 Screen : register(c8);
float4 Projection : register(c9); // depth coefficients, debug mode, unused
float4 Cone : register(c10); // direction and cosine of outer half-angle
float4 Penumbra : register(c11); // inverse cosine interval, zero for points
sampler2D Paint : register(s0);
sampler2D Detail : register(s1);
sampler2D Depth : register(s2);
sampler2D Scene : register(s3);
float3 View(float3 v) {
    return float3(dot(v,AxisX.xyz),dot(v,AxisY.xyz),dot(v,AxisZ.xyz));
}
float3 Position(float3 p) {
    return View(p)+float3(AxisX.w,AxisY.w,AxisZ.w);
}
float3 Unit(float3 v) { return v*rsqrt(max(dot(v,v),1e-10)); }
#ifdef AREA
#include "area.hlsli"
#else
float4 Shade(float3 p,float3 normal,float3 albedo,float3 spec) {
    float3 delta=Source.xyz-p;
    float d2=dot(delta,delta);
    float fade=saturate(1-d2*Source.w);
    clip(fade-1e-7);
    float3 L=Unit(delta);
    float angular=1;
    if (Penumbra.x>0) {
        float t=saturate((dot(-L,Cone.xyz)-Cone.w)*Penumbra.x);
        clip(t-1e-7);
        angular=t*t*(3-2*t);
    }
    if (Projection.z==5) return float4(.25,.25,.25,0);
    float3 N=Unit(normal), H=Unit(L-Unit(p));
    float3 diffuse=Projection.z==3 ? 0 : albedo;
    float3 highlight=Projection.z==2 ? 0 : spec*Material.z*pow(saturate(dot(N,H)),Material.w);
    float attenuation=angular*fade*fade/max(d2,Power.w);
    float fog=saturate(p.z*Material.x+Material.y);
    return float4((diffuse+highlight)*Power.rgb*(saturate(dot(N,L))*attenuation*fog),0);
}
#endif
float2 UV(float2 pixel) { return (pixel+.5)*Screen.xy; }
float3 At(float2 uv) {
    float depth=tex2Dlod(Depth,float4(uv,0,0)).r;
    return float3((uv*2-1)*float2(1,-1)*Screen.zw,1)*(Projection.y/(depth-Projection.x));
}
float3 Shorter(float3 a,float3 b) { return abs(a.z)<abs(b.z) ? a : b; }
float4 LightPlain(float2 pixel:VPOS):COLOR0 {
    float2 uv=UV(pixel);
    float3 p=At(uv);
    float2 x=float2(Screen.x,0),y=float2(0,Screen.y);
    float3 dx=Shorter(At(uv+x)-p,p-At(uv-x));
    float3 dy=Shorter(At(uv+y)-p,p-At(uv-y));
    return Shade(p,cross(dx,dy),tex2D(Scene,uv).rgb,0);
}
struct Plastic { float2 uv:TEXCOORD0; float3 normal:TEXCOORD1; float4 tint:TEXCOORD4; float3 p:TEXCOORD5; };
float4 LightPlastic(Plastic s,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(s.p),View(s.normal),tex2D(Scene,UV(pixel)).rgb,1);
}
float4 LightMapped(Plastic s,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(s.p),View(s.normal),tex2D(Scene,UV(pixel)).rgb,tex2D(Detail,s.uv).rgb);
}
float4 LightBrick(Plastic s):COLOR0 { return Shade(Position(s.p),View(s.normal),Pigment.rgb,1); }
float4 LightVertex(Plastic s):COLOR0 { return Shade(Position(s.p),View(s.normal),s.tint.rgb,1); }
float4 LightTexture(Plastic s):COLOR0 { return Shade(Position(s.p),View(s.normal),tex2D(Paint,s.uv).rgb,1); }
float4 LightTinted(Plastic s):COLOR0 { return Shade(Position(s.p),View(s.normal),tex2D(Paint,s.uv).rgb*s.tint.rgb,1); }
float4 LightDecal(Plastic s):COLOR0 {
    float4 decal=tex2D(Paint,s.uv);
    return Shade(Position(s.p),View(s.normal),lerp(s.tint.rgb,decal.rgb,decal.a),1);
}
float4 LightDual(float3 n:TEXCOORD2,float3 p:TEXCOORD6,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(p),View(n),tex2D(Scene,UV(pixel)).rgb,1);
}
float4 LightMetal2(float3 n:TEXCOORD2,float3 p:TEXCOORD0,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(p),View(n),tex2D(Scene,UV(pixel)).rgb,1);
}
float4 LightMetal3(float3 n:TEXCOORD3,float3 p:TEXCOORD1,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(p),View(n),tex2D(Scene,UV(pixel)).rgb,1);
}
float4 LightMetal4(float3 n:TEXCOORD4,float3 p:TEXCOORD1,float2 pixel:VPOS):COLOR0 {
    return Shade(Position(p),View(n),tex2D(Scene,UV(pixel)).rgb,1);
}
