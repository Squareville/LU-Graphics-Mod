// The replay writes receive weight and an optional octahedral normal.
float4 Control : register(c0);
float4 ViewX : register(c1);
float4 ViewY : register(c2);
float4 ViewZ : register(c3);

float4 Covered() : COLOR0 { return float4(Control.x,0,0,1); }
float4 Encode(float3 world, float emission) {
    float3 n = float3(dot(world,ViewX.xyz),dot(world,ViewY.xyz),dot(world,ViewZ.xyz));
    float scale = dot(abs(n),float3(1,1,1));
    float2 encoded = scale < 1e-6 ? 0 : n.xy * (n.z > 0 ? -0.5 : 0.5) / max(scale,1e-6) + 0.5;
    return float4(Control.x * (1-saturate(emission)),encoded,1);
}
float4 CoveredNormal(float3 world : TEXCOORD1) : COLOR0 {
    return Encode(world,Control.y);
}
float4 CoveredVertex(float3 world : TEXCOORD1, float4 pigment : TEXCOORD4) : COLOR0 {
    return Encode(world,Control.y * pigment.a);
}

sampler2D Visibility : register(s0);
sampler2D Coverage : register(s1);
sampler2D Depth : register(s2);
float4 SurfaceAmbient(float2 uv : TEXCOORD0, out float z : DEPTH) : COLOR0 {
    z = tex2D(Depth,uv).r;
    // Use the nearer side of the pixel footprint for the MSAA depth test.
    // The smaller one-sided slope avoids borrowing depth across silhouettes.
    float2 dx = float2(Control.z,0), dy = float2(0,Control.w);
    float sx = min(abs(tex2D(Depth,uv+dx).r-z),abs(tex2D(Depth,uv-dx).r-z));
    float sy = min(abs(tex2D(Depth,uv+dy).r-z),abs(tex2D(Depth,uv-dy).r-z));
    z = saturate(z - 0.5*(sx+sy));
    float weight = tex2D(Coverage,uv).r;
    float removed = Control.x * weight * (1-tex2D(Visibility,uv).r);
    if (Control.y == 1) return float4(removed.xxx,1);
    if (Control.y == 2) return float4(0,weight,0,1);
    clip(removed - 0.5/255.0);
    return float4((1-removed).xxx,1);
}
