sampler2D Filtered : register(s0);
sampler2D Original : register(s1);

float4 MsaaPublish(float2 uv : TEXCOORD0) : COLOR0 {
    float3 a = tex2D(Filtered,uv).rgb, b = tex2D(Original,uv).rgb;
    float3 d = abs(a - b);
    clip(max(d.r,max(d.g,d.b)) - (0.5 / 255.0));
    return float4(a,1);
}
