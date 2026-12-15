sampler2D Primary : register(s0);
sampler2D Auxiliary : register(s1);
sampler2D Receiver : register(s2);
float4 Projection : register(c0); // p33, p43, 1/p11, 1/p22
float4 Screen : register(c1); // 1/width, 1/height, radius in view units, unused

float4 LinearizeDepth(float2 uv : TEXCOORD0) : COLOR0 {
    float d = tex2D(Primary, uv).r;
    return (d < 1.0 ? Projection.y / (d - Projection.x) : 0.0).xxxx;
}

float3 ViewPosition(float2 uv, float depth) {
    return float3((2.0 * uv - 1.0) * float2(Projection.z, -Projection.w) * depth, depth);
}

float Difference(float z, float center) {
    return z > 0.0 ? abs(z - center) : 1e8;
}

float4 ReconstructNormals(float2 uv : TEXCOORD0) : COLOR0 {
    float center = tex2D(Primary, uv).r;
    if (center <= 0.0) return 0.0;
    float2 dx = float2(Screen.x, 0.0);
    float2 dy = float2(0.0, Screen.y);
    float zl = tex2D(Primary, uv - dx).r;
    float zr = tex2D(Primary, uv + dx).r;
    float zt = tex2D(Primary, uv - dy).r;
    float zb = tex2D(Primary, uv + dy).r;
    float4 diff = float4(Difference(zl, center), Difference(zr, center),
                         Difference(zt, center), Difference(zb, center));
    float limit = max(center * 0.022, 0.07);
    if (min(diff.x, diff.y) > limit || min(diff.z, diff.w) > limit) return 0.0;
    float3 p = ViewPosition(uv, center);
    float3 u = diff.x < diff.y ? p - ViewPosition(uv - dx, zl) : ViewPosition(uv + dx, zr) - p;
    float3 v = diff.z < diff.w ? p - ViewPosition(uv - dy, zt) : ViewPosition(uv + dy, zb) - p;
    float3 n = cross(u, v);
    float magnitude = dot(n, n);
    if (magnitude <= 1e-14) return 0.0;
    n *= rsqrt(magnitude);
    n *= dot(n, p) > 0.0 ? -1.0 : 1.0;
    return float4(n * 0.5 + 0.5, 1.0);
}

float Horizon(float2 uv, float3 p, float3 toEye, float3 normal, float openHorizon) {
    if (any(uv <= 0.0) || any(uv >= 1.0)) return openHorizon;
    float z = tex2Dlod(Primary, float4(uv, 0.0, 0.0)).r;
    if (z <= 0.0) return openHorizon;
    float3 delta = ViewPosition(uv, z) - p;
    float distance = length(delta);
    // A rounded screen offset can lie outside the mathematical slice. Test
    // against the actual tangent plane before letting it raise the horizon.
    // Allow two D24 steps in view space plus a small normal error at grazing angles.
    float depthError = 2.0 * p.z * p.z / (-Projection.y * 16777215.0);
    // Reject coplanar samples using the real triangle, even on smooth meshes.
    float height = dot(delta, normal);
    float bias = depthError + 0.02 * distance;
    if (height <= bias) return openHorizon;
    float falloff = saturate((Screen.z - distance) / (0.65 * Screen.z));
    return lerp(openHorizon, dot(delta, toEye) / max(distance, 1e-5), falloff * smoothstep(bias, 2 * bias, height));
}

// Antiderivative of the cosine-weighted visibility along one half of a view slice.
float Arc(float h, float sinN, float cosN) {
    return 0.25 * (cosN + 2.0 * h * sinN - cos(2.0 * h) * cosN - sin(2.0 * h) * sinN);
}

sampler2D Scene : register(s3);
#include "unlit.hlsli"

// The resolved scene includes specular and emissive color. Limit brilliant donors.
float3 Donor(float2 uv) {
    float3 rgb = tex2Dlod(Scene,float4(uv,0,0)).rgb;
    return rgb * (1 - UnlitGate(rgb));
}

// R retains visibility. GBA store occlusion-weighted incident RGB.
float4 Integrate(float2 uv, bool bounce) {
    const float4 clearValue = float4(1,0,0,0);
    float z = tex2D(Primary, uv).r;
    float3 packed = tex2D(Auxiliary, uv).rgb;
    if (z <= 0.0 || !any(packed > 0.0)) return clearValue;
    float3 geometric = normalize(packed * 2.0 - 1.0);
    float3 normal = geometric;
    float3 receiver = tex2D(Receiver,uv).rgb;
    if (receiver.r > 0 && any(receiver.gb > 0)) {
        float2 xy = receiver.gb * 2 - 1;
        float3 authored = normalize(float3(xy, -max(0, 1 - abs(xy.x) - abs(xy.y))));
        // Match winding even on two-sided surfaces and off-axis silhouettes.
        normal = dot(authored,geometric) < 0 ? -authored : authored;
    }
    float3 p = ViewPosition(uv, z);
    float3 toEye = -normalize(p);
    float2 radiusUV = 0.5 * Screen.z / (z * Projection.zw);
    float pixelRadius = min(radiusUV.x / Screen.x, radiusUV.y / Screen.y);
    if (pixelRadius < 2.0) return clearValue;
    radiusUV *= min(1.0, 96.0 / pixelRadius);
    // Interleaved gradient noise breaks up the old repeating diagonal ramp.
    float2 pixel = floor(uv / Screen.xy);
    float jitter = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    float radial = frac(dot(pixel, float2(0.754877666, 0.569840296)));

    float3 incoming = 0;
    float obscured = 0.0;
    float unobstructed = 0.0;

    [loop] for (int slice = 0; slice < 4; ++slice) {
        float angle = 3.14159265 * (slice + jitter) / 4.0;
        float2 dir = float2(cos(angle), sin(angle));
        float3 axis = normalize(cross(float3(dir, 0.0), toEye));
        float3 tangent = normalize(cross(toEye, axis));
        float sinN = dot(normal, tangent);
        float cosN = max(0.0, dot(normal, toEye));
        float projected = length(float2(sinN, cosN));
        float invProjected = rcp(max(projected, 1e-5));
        sinN *= invProjected;
        cosN *= invProjected;
        float n = atan2(sinN, max(cosN, 1e-5));
        float2 nearPlus = uv, nearMinus = uv;
        float plus = -sinN;
        float minus = sinN;

        [loop] for (int stepIndex = 0; stepIndex < 5; ++stepIndex) {
            float t = (stepIndex + 0.5 + 0.5 * frac(radial + slice * 0.618034)) / 5.0;
            float2 offset = float2(dir.x, -dir.y) * (t * t) * radiusUV;
            offset = round(offset / Screen.xy) * Screen.xy;
            if (any(abs(offset) > 0.0)) {
                float hp = Horizon(uv + offset, p, toEye, geometric, -sinN);
                float hm = Horizon(uv - offset, p, toEye, geometric, sinN);
                if (bounce && hp > plus) nearPlus = uv + offset;
                if (bounce && hm > minus) nearMinus = uv - offset;
                plus = max(plus,hp);
                minus = max(minus,hm);
            }
        }
        float openArc = cosN + n * sinN;
        unobstructed += projected * openArc;
        // An open slice adds exactly zero, independent of acos/atan2 precision.
        if (plus <= -sinN && minus <= sinN) continue;
        float h1 = acos(clamp(plus, -1.0, 1.0));
        float h0 = -acos(clamp(minus, -1.0, 1.0));
        h1 = clamp(h1, n - 1.57079633, n + 1.57079633);
        h0 = clamp(h0, n - 1.57079633, n + 1.57079633);
        float left = Arc(h0, sinN, cosN), right = Arc(h1, sinN, cosN);
        float blocked = projected * max(0, openArc - left - right);
        obscured += blocked;
        if (bounce) {
            // Split the blocked arc between the two winning horizon samples.
            float a = minus > sinN ? max(0, Arc(n-1.57079633,sinN,cosN)-left) : 0;
            float b = plus > -sinN ? max(0, Arc(n+1.57079633,sinN,cosN)-right) : 0;
            incoming += blocked * (a*Donor(nearMinus)+b*Donor(nearPlus)) / max(a+b,1e-5);
        }
    }
    float scale = rcp(max(unobstructed,1e-5));
    return saturate(float4(1 - obscured*scale, incoming*scale));
}
float4 IntegrateHorizons(float2 uv : TEXCOORD0) : COLOR0 {
    return Integrate(uv,false).rrrr;
}
float4 IntegrateBounce(float2 uv : TEXCOORD0) : COLOR0 {
    return Integrate(uv,true);
}

float4 FilterVisibility(float2 uv) {
    float z = tex2D(Primary, uv).r;
    if (z <= 0.0) return float4(1,0,0,0);
    float4 total = 0.0;
    float weightSum = 0.0;
    [loop] for (int y = -2; y <= 2; ++y) {
        [unroll] for (int x = -2; x <= 2; ++x) {
            float2 tap = uv + float2(x, y) * Screen.xy;
            float neighbor = tex2Dlod(Primary, float4(tap,0,0)).r;
            float depthWeight = saturate(1.0 - Difference(neighbor, z) / max(0.05, 0.006 * z));
            float weight = depthWeight * exp2(-0.32 * (x * x + y * y));
            total += weight * tex2Dlod(Auxiliary, float4(tap,0,0));
            weightSum += weight;
        }
    }
    return saturate(total / max(weightSum, 1e-5));
}

float4 DenoiseVisibility(float2 uv : TEXCOORD0) : COLOR0 {
    return FilterVisibility(uv).rrrr;
}
float4 DenoiseBounce(float2 uv : TEXCOORD0) : COLOR0 {
    return FilterVisibility(uv);
}
