sampler2D Scene : register(s0);
float4 Lens : register(c0); // vignette strength, radius, softness, aberration
float4 Grain : register(c1); // strength, frame seed, grid width and height

float filmNoise(float2 uv) {
    float2 p = uv * Grain.zw - 0.5;
    float2 cell = floor(p);
    float2 f = frac(p);
    // Hash four neighboring cells together, then interpolate. Normalize the
    // weights so changing grain size doesn't also change its contrast.
    float4 x = cell.x + float4(0, 1, 0, 1);
    float4 y = cell.y + float4(0, 0, 1, 1);
    x = frac(x * 0.75487767 + Grain.y);
    y = frac(y * 0.56984029 - Grain.y);
    float4 h = frac((x + 1.37) * (y + 2.19) * 17.83);
    h = frac(h * (h + 7.13) * 31.71);
    h = frac(h * (h + 3.17) * 19.43);
    float4 weights = float4(1-f.x, f.x, 1-f.x, f.x) * float4(1-f.y, 1-f.y, f.y, f.y);
    return dot(h - 0.5, weights) * rsqrt(dot(weights, weights));
}

float4 CameraEffects(float2 uv : TEXCOORD0) : COLOR0 {
    float4 color = tex2D(Scene, uv);
    float2 radial = uv - 0.5;
    float radiusSq = 4 * dot(radial, radial);
    [branch] if (Lens.w > 0) {
        // Cubic radial displacement. At full strength each channel shifts
        // three pixels at the side of a 1920-wide image.
        float2 shift = radial * radiusSq * (Lens.w / 320);
        color.r = tex2Dlod(Scene, float4(uv + shift, 0, 0)).r;
        color.b = tex2Dlod(Scene, float4(uv - shift, 0, 0)).b;
    }
    float edge = smoothstep(Lens.y, Lens.y + max(Lens.z, 0.0001), sqrt(radiusSq));
    // Fade the effect out on bright highlights without shifting hue.
    float peak = max(color.r, max(color.g, color.b));
    color.rgb *= 1 - Lens.x * edge * (1 - smoothstep(0.5, 1, peak));
    [branch] if (Grain.x > 0) {
        float luma = saturate(dot(color.rgb, float3(0.2126, 0.7152, 0.0722)));
        float midtones = 4 * luma * (1 - luma);
        color.rgb += filmNoise(uv) * midtones * (Grain.x * 0.16);
    }
    return color;
}
