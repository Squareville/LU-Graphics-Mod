sampler2D Source : register(s0);
float4 Step : register(c0);

float4 Downsample(float2 uv : TEXCOORD0) : COLOR0
{
    float2 d = 0.5 * Step.xy;
    return 0.25 * (tex2D(Source, uv + float2(-d.x, -d.y)) +
                   tex2D(Source, uv + float2( d.x, -d.y)) +
                   tex2D(Source, uv + float2(-d.x,  d.y)) +
                   tex2D(Source, uv + float2( d.x,  d.y)));
}

// Normalized 17-tap Gaussian (sigma 3 texels). Each bilinear lookup
// combines adjacent weights on one side of the center.
float4 Blur(float2 uv : TEXCOORD0) : COLOR0
{
    float2 a = Step.xy * 1.458430;
    float2 b = Step.xy * 3.403985;
    float2 c = Step.xy * 5.351806;
    float2 d = Step.xy * 7.302941;
    return 0.13357122 * tex2D(Source, uv) +
           0.23330843 * (tex2D(Source, uv + a) + tex2D(Source, uv - a)) +
           0.13592781 * (tex2D(Source, uv + b) + tex2D(Source, uv - b)) +
           0.05138318 * (tex2D(Source, uv + c) + tex2D(Source, uv - c)) +
           0.01259497 * (tex2D(Source, uv + d) + tex2D(Source, uv - d));
}
