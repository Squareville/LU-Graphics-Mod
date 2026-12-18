// Keep the game's quad, transform and texture coordinates. Shader model 3
// requires a matching vertex stage for the wider pixel kernel.
row_major float4x4 Transform : register(c0);
void BokehVS(float3 position : POSITION, float2 uv : TEXCOORD0,
             out float4 clip : POSITION, out float2 coord : TEXCOORD0) {
    clip = mul(Transform, float4(position, 1));
    coord = uv;
}

sampler2D Scene : register(s0);
float2 Radius : register(c16);

float4 BokehPS(float2 uv : TEXCOORD0) : COLOR0 {
    // Opposite pairs keep the disk centered as its radius animates.
    // Accumulate in approximate linear light so small highlights stay visible.
    float4 sum = 0;
    [unroll] for (int i = 0; i < 32; ++i) {
        float angle = i * 2.39996323;
        float2 delta = Radius * sqrt((i + 0.5) / 32.0) * float2(cos(angle), sin(angle));
        float4 a = tex2D(Scene, uv + delta);
        float4 b = tex2D(Scene, uv - delta);
        sum += float4(a.rgb * a.rgb + b.rgb * b.rgb, a.a + b.a);
    }
    return float4(sqrt(sum.rgb / 64), sum.a / 64);
}
