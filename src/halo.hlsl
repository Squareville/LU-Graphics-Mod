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

float4 Blur(float2 uv : TEXCOORD0) : COLOR0
{
    float2 a = Step.xy * 1.384615;
    float2 b = Step.xy * 3.230769;
    return 0.227027 * tex2D(Source, uv) +
           0.316216 * (tex2D(Source, uv + a) + tex2D(Source, uv - a)) +
           0.070270 * (tex2D(Source, uv + b) + tex2D(Source, uv - b));
}
