// Heitz et al., Real-Time Polygonal-Light Shading with Linearly Transformed
// Cosines (2016). GGX tables and attribution in third_party/ltc.
sampler2D InverseLTC : register(s4);
sampler2D MagnitudeLTC : register(s5);
float4 Right : register(c12); // unit axis and half width
float4 Up : register(c13);    // unit axis and half height
float2 Lookup(float2 uv) { return (saturate(uv)*63+.5)/64; }

// Vector area of a spherical edge, normalized for a cosine distribution.
float3 Edge(float3 a,float3 b) {
    float3 axis=cross(a,b);
    return Unit(axis)*(acos(clamp(dot(a,b),-1,1))*(.5/3.14159265));
}
float Integral(float3 center,float3 x,float3 y,float winding) {
    float3 a=Unit(center-x-y),b=Unit(center+x-y);
    float3 c=Unit(center+x+y),d=Unit(center-x+y);
    float3 sum=(Edge(a,b)+Edge(b,c)+Edge(c,d)+Edge(d,a))*winding;
    float size=length(sum);
    // Spherical-cap approximation for partial visibility above the horizon.
    float2 uv=Lookup(float2(.5+.5*sum.z/max(size,1e-7),size));
    return size*tex2Dlod(MagnitudeLTC,float4(uv,0,0)).w;
}
float4 Shade(float3 p,float3 normal,float3 albedo,float3 spec) {
    float3 delta=Source.xyz-p;
    float side=dot(delta,Cone.xyz);
    if (Penumbra.y==0) clip(-side);
    clip(abs(side)-1e-6);
    // Range is measured from the closest point on the rectangle.
    float3 gap=float3(max(abs(dot(delta,Right.xyz))-Right.w,0),
                      max(abs(dot(delta,Up.xyz))-Up.w,0),side);
    float fade=saturate(1-dot(gap,gap)*Source.w);
    clip(fade-1e-7);
    if (Projection.z==5) return float4(.25,.25,.25,0);
    float3 n=Unit(normal),v=Unit(-p);
    float nv=saturate(dot(n,v));
    float3 tangent=v-n*nv;
    if (dot(tangent,tangent)<1e-8)
        tangent=cross(n,abs(n.y)<.9 ? float3(0,1,0) : float3(1,0,0));
    tangent=Unit(tangent);
    float3x3 frame=float3x3(tangent,cross(n,tangent),n);
    float3 x=Right.xyz*Right.w,y=Up.xyz*Up.w;
    float winding=sign(side);
    float diffuse=Integral(mul(frame,delta),mul(frame,x),mul(frame,y),winding);
    float2 uv=Lookup(float2(Material.w,sqrt(1-nv)));
    float4 m=tex2Dlod(InverseLTC,float4(uv,0,0));
    float magnitude=tex2Dlod(MagnitudeLTC,float4(uv,0,0)).x;
    float3x3 transform=mul(float3x3(m.x,0,m.z,0,1,0,m.y,0,m.w),frame);
    float gloss=Integral(mul(transform,delta),mul(transform,x),mul(transform,y),winding);
    float3 result=Projection.z==3 ? 0 : albedo*diffuse;
    if (Projection.z!=2 && nv>0) result+=spec*(Material.z*magnitude*gloss);
    float fog=saturate(p.z*Material.x+Material.y);
    return float4(result*Power.rgb*(fog*fade*fade),0);
}
