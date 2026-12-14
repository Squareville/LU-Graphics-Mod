float4 EmissiveControl : register(c3);
float4 BrickPigment : register(c8);
float4 Variant : register(c12);
sampler2D ColorMap : register(s1);

float4 Radiance(float3 pigment, float weight)
{
    return float4(max(pigment, 0) * saturate(weight * EmissiveControl.r) * Variant.x, 0);
}

float4 ExtractBrick() : COLOR0
{
    return Radiance(BrickPigment.rgb, 1);
}

float4 ExtractVertex(float4 pigment : TEXCOORD4) : COLOR0
{
    return Radiance(pigment.rgb, pigment.a);
}

float4 ExtractTexture(float2 uv : TEXCOORD0) : COLOR0
{
    return Radiance(tex2D(ColorMap, uv).rgb, 1);
}

float4 ExtractVertexTexture(float2 uv : TEXCOORD0, float4 pigment : TEXCOORD4) : COLOR0
{
    return Radiance(tex2D(ColorMap, uv).rgb * pigment.rgb, pigment.a);
}

sampler2D Scene : register(s0);
sampler2D InnerHalo : register(s1);
sampler2D NearHalo : register(s2);
sampler2D MidHalo : register(s3);
sampler2D FarHalo : register(s4);

float4 ComposeAuthored(float2 uv : TEXCOORD0) : COLOR0
{
    float3 stock = tex2D(Scene, uv).rgb;
    float3 halo = 0.045 * tex2D(InnerHalo, uv).rgb
                + 0.040 * tex2D(NearHalo, uv).rgb
                + 0.035 * tex2D(MidHalo, uv).rgb
                + 0.020 * tex2D(FarHalo, uv).rgb;
    // Compress the halo into the remaining headroom without scaling the stock image.
    float room = saturate(1 - max(stock.r, max(stock.g, stock.b)));
    halo *= room / max(room + max(halo.r, max(halo.g, halo.b)), 1e-6);
    return float4(saturate(stock + halo), 1);
}
