sampler2D CameraDepth : register(s0);
sampler2D Coverage : register(s1);
sampler2D LightDepth : register(s2);
row_major float4x4 ViewToLight : register(c0);
float4 Projection : register(c4);
float4 Screen : register(c6);
float4 Compare : register(c7);

float3 decodeNormal(float2 encoded) {
    float2 xy=encoded*2-1;
    return normalize(float3(xy,-max(0,1-abs(xy.x)-abs(xy.y))));
}

// In this pass s0 is the exact coverage texture consumed by visibility().
float4 ShadowNormals(float2 uv : TEXCOORD0) : COLOR0 {
    float3 receiver=tex2D(CameraDepth,uv).rgb;
    if (receiver.r<=0) return float4(0,0,0,1);
    if (!any(receiver.gb>0)) return float4(1,0,1,1);
    float3 n=decodeNormal(receiver.gb);
    return float4(float3(n.xy,-n.z)*.5+.5,1);
}
float4 Settings : register(c5); // inverse map size, texel depth, isolate, strength

// A directional disk with an 8 degree half-angle. Bound the footprint
// to keep distant scenery from washing out the local map.
static const float maxRadius=40;
static const float tangent=0.14054083;

float2 rotateTap(float2 v) {
    // Golden angle. Fixed in light space to avoid animated noise.
    return float2(-.73736888*v.x-.67549029*v.y,.67549029*v.x-.73736888*v.y);
}

float separation(float2 pixel, float2 offset, float depth, float2 slope) {
    float2 tap=floor(pixel+offset+.5);
    float blocker=tex2Dlod(LightDepth,float4((tap+.5)*Settings.x,0,0)).r;
    return (depth+dot(slope,tap-pixel)-blocker)/Settings.y;
}

float softShadow(float2 pixel, float depth, float2 slope, float contact) {
    float2 direction=float2(1,0);
    float sum=0, count=0;
    // Include the center, then search from contact to the outer disk.
    [loop] for (int i=0;i<17;++i) {
        // Retain the original inner 10 texels and spread the outer eight taps.
        float searchRadius=i<=8 ? i*1.25 : 10+(i-8)*((maxRadius-10)/8);
        float2 delta=direction*searchRadius;
        float gap=separation(pixel,delta,depth,slope);
        float valid=step(.7,gap)*step(searchRadius,gap*tangent+1.5);
        sum+=valid*gap;
        count+=valid;
        direction=rotateTap(direction);
    }
    float radius=min(maxRadius,tangent*sum/max(1,count));
    [branch] if (radius<=1) return contact;
    float blocked=0;
    [loop] for (int j=0;j<48;++j) {
        float2 delta=direction*(radius*sqrt((j+.5)/48));
        blocked+=step(.7,separation(pixel,delta,depth,slope));
        direction=rotateTap(direction);
    }
    return lerp(contact,blocked/48,smoothstep(1,3,radius));
}

// Take the one-sided depth change that stays on this surface. Differencing
// across a silhouette can turn a distant background into a steep receiver.
float depthStep(float2 uv, float2 offset, float z, out float nearer) {
    float forward=tex2D(CameraDepth,uv+offset).r-z;
    float backward=z-tex2D(CameraDepth,uv-offset).r;
    nearer=max(-forward,backward);
    return abs(forward)<abs(backward) ? forward : backward;
}

float4 visibility(float2 uv, out float z, bool soft) {
    z=tex2D(CameraDepth,uv).r;
    float distance=Projection.y/(z-Projection.x);
    // Texture centers are i+0.5, but D3D9 rasterizes at integer pixels.
    float2 ndc=(uv*2-1-Screen.xy)*float2(1,-1);
    float3 ray=float3(ndc*Projection.zw,1);
    float3 eye=ray*distance;
    float3 receiver=tex2D(Coverage,uv).rgb;
    // Same folded view-space normals as GTAO. Zero GB means no authored
    // normal. Keep the depth gradient and native comparison on the real surface.
    float3 q=mul(float4(eye,1),ViewToLight).xyz;
    float incidence=1;
    if (any(receiver.gb>0)) {
        float3 n=decodeNormal(receiver.gb);
        if (dot(n,ray)>0) n=-n;
        float3 shift=mul(n*Screen.w,(float3x3)ViewToLight);
        float cosine=shift.z/Settings.y;
        incidence=-cosine;
        // Fade out on the unlit side rather than reversing the offset there.
        float grazing=sqrt(saturate(1-cosine*cosine));
        q+=shift*(.75*grazing*smoothstep(0,.25,-cosine));
    }
    float2 pixel=(q.xy*float2(.5,-.5)+.5)/Settings.x;
    // Form tangents analytically from the perspective depth gradient.
    float2 dx=float2(Screen.x,0), dy=float2(0,Screen.y);
    float nearX,nearY;
    float2 gradient=float2(depthStep(uv,dx,z,nearX),depthStep(uv,dy,z,nearY));
    float2 dz=gradient/(Projection.x-z);
    float3 vx=float3(2*dx*Projection.zw,0)+ray*dz.x;
    float3 vy=float3(-2*dy*Projection.zw,0)+ray*dz.y;
    float3 a=mul(vx,(float3x3)ViewToLight);
    float3 b=mul(vy,(float3x3)ViewToLight);
    float3 plane=cross(a,b);
    float2 slope=plane.xy*float2(-2,2)*Settings.x/(abs(plane.z)>1e-16 ? plane.z : 1);
    slope=clamp(slope,-16*Settings.y,16*Settings.y)*Compare.x;
    float weight=receiver.r;
    float fade=saturate((1-max(abs(q.x),abs(q.y)))*8);
    fade*=saturate(min(q.z,1-q.z)*16);
    float occlusion=0;
    [branch] if (weight*fade>0 && z<1) {
        // Continuous tent weights over point depth comparisons. D3D9
        // raster centers are at integer pixels, texture centers at i+0.5.
        [unroll] for (int y=-1;y<=2;y++) {
            [unroll] for (int x=-1;x<=2;x++) {
                float2 delta=float2(x,y)-frac(pixel);
                float2 tap=(floor(pixel)+float2(x,y)+.5)*Settings.x;
                float blocker=tex2Dlod(LightDepth,float4(tap,0,0)).r;
                float2 w=(2-abs(delta))*.25;
                occlusion+=w.x*w.y*step(blocker+Settings.y*.7,q.z+dot(slope,delta));
            }
        }
        if (soft) occlusion=softShadow(pixel,q.z,slope,occlusion);
    }
    // Defer material and normal weighting to the native MSAA faces.
    if (Compare.y>0) return (occlusion*fade).xxxx;
    // Approximate the directional contribution in the already-lit scene.
    // Missing authored normals keep unit incidence.
    weight*=saturate(incidence);
    occlusion*=weight*fade;
    if (Settings.z>0) return float4((1-occlusion).xxx,1);
    // Only the native depth test needs the near edge of the pixel footprint.
    // Reuse the smaller one-sided slopes to avoid crossing silhouettes.
    float footprint=Screen.z*(abs(gradient.x)+abs(gradient.y));
    // At a steep crease the adjacent pixel can be much nearer than the
    // samples inside this pixel. Cap its contribution instead of dropping
    // it abruptly. Keep the center depth for all shadow lookups.
    if (Screen.z>0) {
        float limit=Screen.w*(Projection.x-z)/distance;
        float nearer=min(max(nearX,nearY),limit);
        if (nearer>footprint) footprint=nearer+2.0/16777215.0;
    }
    z=saturate(z-footprint);
    return float4(0,0,0,occlusion*Settings.w);
}

float4 ShadowVisibility(float2 uv : TEXCOORD0, out float z : DEPTH) : COLOR0 {
    return visibility(uv,z,false);
}

float4 SoftShadowVisibility(float2 uv : TEXCOORD0, out float z : DEPTH) : COLOR0 {
    return visibility(uv,z,true);
}
