sampler2D Scene : register(s0);
float4 Vignette : register(c0); // strength, radius, softness

float4 CameraEffects(float2 uv : TEXCOORD0) : COLOR0 {
    float4 color = tex2D(Scene, uv);
    float radius = length(2 * uv - 1);
    float edge = smoothstep(Vignette.y, Vignette.y + max(Vignette.z, 0.0001), radius);
    // Fade the effect out on bright highlights without shifting hue.
    float peak = max(color.r, max(color.g, color.b));
    color.rgb *= 1 - Vignette.x * edge * (1 - smoothstep(0.5, 1, peak));
    return color;
}
