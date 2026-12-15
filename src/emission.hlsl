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

float4 MarkUnlit() : COLOR0
{
    return float4(0, 0, 0, 1);
}

// Use the same resolved brightness for the diagnostic and the actual bloom.
float UnlitGate(float3 scene)
{
    return smoothstep(0.75, 1.0, max(scene.r, max(scene.g, scene.b)));
}

float4 CombineEmission(float2 uv : TEXCOORD0) : COLOR0
{
    float4 source = tex2D(InnerHalo, uv);
    if (any(source.rgb > 0)) return source;
    float3 scene = tex2D(Scene, uv).rgb;
    return float4(scene * (source.a * UnlitGate(scene)), 0);
}

// Debug reads level zero before any filtering. Ignore stale data on empty frames.
float4 HasDraws : register(c0);
float4 DebugEmission(float2 uv : TEXCOORD0) : COLOR0
{
    float4 source = tex2D(InnerHalo, uv);
    float3 scene = tex2D(Scene, uv).rgb;
    if (HasDraws.x && any(source.rgb > 0)) return float4(0, 1, 0, 1);
    if (HasDraws.x && source.a > 0) {
        float gate = UnlitGate(scene);
        float yellow = 0.5 + 0.5 * gate;
        return gate > 0 ? float4(yellow, yellow, 0, 1) : float4(0, 0, 1, 1);
    }
    float gray = dot(scene, float3(0.299, 0.587, 0.114)) * 0.4;
    return float4(gray.xxx, 1);
}

float4 ComposeAuthored(float2 uv : TEXCOORD0) : COLOR0
{
    float3 stock = tex2D(Scene, uv).rgb;
    float3 halo = 0.032 * tex2D(InnerHalo, uv).rgb
                + 0.070 * tex2D(NearHalo, uv).rgb
                + 0.190 * tex2D(MidHalo, uv).rgb
                + 0.408 * tex2D(FarHalo, uv).rgb;
    halo *= 1.50;
    // Compress the halo into the remaining headroom without scaling the stock image.
    float room = saturate(1 - max(stock.r, max(stock.g, stock.b)));
    halo *= room / max(room + max(halo.r, max(halo.g, halo.b)), 1e-6);
    return float4(saturate(stock + halo), 1);
}
