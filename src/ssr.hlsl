// Single-sample material replay. Store view normal, reflection weight and roughness.
float4 Material : register(c0); // roughness, emission, material weight, unused
float4 AxisX : register(c1);
float4 AxisY : register(c2);
float4 AxisZ : register(c3);
float4 Fog : register(c5);
sampler2D Gloss : register(s1);

float4 Pack(float3 normal, float3 position, float mask) {
    float3 n=float3(dot(normal,AxisX.xyz),dot(normal,AxisY.xyz),dot(normal,AxisZ.xyz));
    float norm=dot(abs(n),1);
    if (norm<1e-6) return 0;
    n/=norm;
    if (n.z<0) n.xy=(1-abs(n.yx))*float2(n.x>=0 ? 1 : -1,n.y>=0 ? 1 : -1);
    float fog=saturate(dot(float4(position,1),AxisZ)*Fog.x+Fog.y);
    return float4(n.xy*.5+.5,mask*Material.z*fog,Material.x);
}
float4 PlasticMask(float3 n:TEXCOORD1,float3 p:TEXCOORD5):COLOR0 {
    return Pack(n,p,1-saturate(Material.y));
}
float4 VertexMask(float3 n:TEXCOORD1,float3 p:TEXCOORD5,float4 tint:TEXCOORD4):COLOR0 {
    return Pack(n,p,1-saturate(Material.y*tint.a));
}
// Dual-UV minifig shaders use overlay alpha for tinting. Their plastic response is uniform.
float4 DualMask(float3 n:TEXCOORD2,float3 p:TEXCOORD6):COLOR0 {
    return PlasticMask(n,p);
}
// Only the mapped variants use alpha to scale the native cubemap.
float4 MappedMask(float3 n:TEXCOORD1,float3 p:TEXCOORD5,float2 uv:TEXCOORD0):COLOR0 {
    return Pack(n,p,lerp(.35,1,tex2D(Gloss,uv).a)*(1-saturate(Material.y)));
}
float4 Metal2(float3 n:TEXCOORD2,float3 p:TEXCOORD0):COLOR0 { return Pack(n,p,1); }
float4 Metal3(float3 n:TEXCOORD3,float3 p:TEXCOORD1):COLOR0 { return Pack(n,p,1); }
float4 Metal4(float3 n:TEXCOORD4,float3 p:TEXCOORD1):COLOR0 { return Pack(n,p,1); }

sampler2D LinearZ : register(s0);
sampler2D Mask : register(s1);
sampler2D Scene : register(s2);
float4 Camera : register(c0); // reciprocal projection xy, near plane, max length
float4 Pixel : register(c1); // inverse scene size, inverse trace size
float4 Settings : register(c2); // strength, steps, debug, filter axis or grazing strength

float3 Decode(float2 rg) {
    float2 f=rg*2-1;
    float3 n=float3(f,1-dot(abs(f),1));
    n.xy-=float2(f.x>=0 ? 1 : -1,f.y>=0 ? 1 : -1)*saturate(-n.z);
    return normalize(n);
}
float2 Snap(float2 uv) { return (floor(uv/Pixel.xy)+.5)*Pixel.xy; }
// Use the same relative depth tolerance for hit validation and color reconstruction.
float DepthWeight(float z,float reference) {
    return saturate((.015-abs(z-reference)/reference)/.009);
}
float4 HitTap(float2 uv,float target,float weight) {
    float z=tex2Dlod(LinearZ,float4(uv,0,0)).r;
    return float4(tex2Dlod(Scene,float4(uv,0,0)).rgb,1)*(weight*DepthWeight(z,target));
}
// Reconstruct subpixel color from the hit layer only. Blur the resulting
// reflections on the receiver, where ray length and confidence are available.
float4 HitColor(float2 uv,float target,float diameter) {
    float2 cell=uv/Pixel.xy-.5, f=frac(cell);
    float2 a=(floor(cell)+.5)*Pixel.xy;
    float4 sum=HitTap(a,target,(1-f.x)*(1-f.y));
    sum+=HitTap(a+float2(Pixel.x,0),target,f.x*(1-f.y));
    sum+=HitTap(a+float2(0,Pixel.y),target,(1-f.x)*f.y);
    sum+=HitTap(a+Pixel.xy,target,f.x*f.y);
    float3 center=sum.rgb/max(sum.a,.001);
    // Estimate coverage across the projected cone. Rejected layers lower
    // coverage instead of contributing their colors to a narrow silhouette.
    float4 result=float4(center,1);
    if (diameter<=1) return result;
    // Match the per-axis variance of a half-diameter Gaussian with a ring.
    // Limit the radius to the previous coarsest mip footprint.
    float2 r=Pixel.xy*min(diameter*sqrt(.5),32);
    float4 ring=0;
    [unroll] for (int i=0;i<8;++i) {
        float angle=(i+.5)*.7853981634;
        ring+=HitTap(uv+r*float2(cos(angle),sin(angle)),target,1);
    }
    return lerp(result,(result+ring)/9,saturate(diameter-1));

}
float4 TraceRays(float2 uv:TEXCOORD0,out float4 rayLength:COLOR1):COLOR0 {
    rayLength=0;
    uv=Snap(uv);
    float4 m=tex2D(Mask,uv);
    float z=tex2D(LinearZ,uv).r;
    if (m.b==0 || z<=0) return 0;
    float2 proj=Camera.xy*float2(2,-2);
    float3 p=float3((uv-.5)*proj,1)*z;
    float3 n=Decode(m.xy);
    if (dot(p,n)>0) n=-n;
    float3 dir=reflect(normalize(p),n);
    // Offset by a quarter of a pixel in view space. Keep the original
    // receiver plane for validation, but project both ends of the biased ray.
    float bias=.25*z*min(abs(proj.x)*Pixel.x,abs(proj.y)*Pixel.y);
    float3 origin=p+n*bias;
    if (origin.z<=Camera.z) return 0;
    uv=origin.xy/(origin.z*proj)+.5;
    float reach=Camera.w;
    if (dir.z<0) reach=min(reach,(origin.z-Camera.z)/-dir.z);
    if (reach<=0) return 0;
    float3 end=origin+dir*reach;
    float2 delta=end.xy/(end.z*proj)+.5-uv;
    float2 extent=abs(delta)/Pixel.xy;
    float lengthPx=max(extent.x,extent.y);
    if (lengthPx<2) return 0;
    // Clip the DDA to the viewport and interpolate reciprocal depth along it.
    float2 edge=float2(delta.x>0 ? 1-uv.x : uv.x,delta.y>0 ? 1-uv.y : uv.y);
    float2 limit=edge/max(abs(delta),1e-7);
    float stop=min(1,min(limit.x,limit.y));
    // Walk in major-axis pixels with a few contiguous samples at contact.
    // Subdivide the remaining visible line uniformly within the quality budget.
    float pixels=stop*lengthPx;
    float stride=max(1,(pixels-5)/(Settings.y-4));
    float invStart=1/origin.z, slope=(1/end.z-invStart)/lengthPx;
    float2 stepUV=delta/lengthPx;
    float prev=1, prevZ=1/(invStart+slope);
    float prevSurface=tex2Dlod(LinearZ,float4(uv+stepUV,0,0)).r;
    float direction=dir.z>=0 ? 1 : -1;
    [loop] for (int i=0;i<64;++i) {
        if (prev>=pixels || i>=Settings.y) break;
        float t=min(pixels,prev+(i<4 ? 1 : stride));
        float surface=tex2Dlod(LinearZ,float4(uv+stepUV*t,0,0)).r;
        float rayZ=1/(invStart+slope*t);
        // Require a crossing, not proximity to a thickened depth sample.
        // A new layer can also enter between samples at a silhouette.
        bool crossed=(rayZ-surface)*direction>=0 &&
            ((surface-prevZ)*direction>=0 || (prevSurface>0 && (prevSurface-prevZ)*direction>0));
        if (surface>0 && crossed && (prevZ-surface)*direction<=surface*.006) {
            float lo=prev,hi=t;
            // Retain the depth on the far side of the bracket. Refine to
            // subpixel accuracy, then intersect that layer in reciprocal Z.
            float target=surface;
            [loop] for (int j=0;j<7 && hi-lo>.5;++j) {
                float mid=(lo+hi)*.5;
                float sampleZ=tex2Dlod(LinearZ,float4(uv+stepUV*mid,0,0)).r;
                float midZ=1/(invStart+slope*mid);
                // On a ray toward the camera, the gap before a foreground
                // silhouette still samples the receiver behind the ray.
                // Do not move the bracket onto that background layer.
                if (sampleZ<=0 || (midZ-sampleZ)*direction<0 ||
                    (prevZ-sampleZ)*direction>sampleZ*.006) lo=mid;
                else { hi=mid; target=sampleZ; }
            }
            float hit=hi;
            if (abs(slope)>1e-10) hit=clamp((1/target-invStart)/slope,lo,hi);
            float2 pos=uv+stepUV*hit;
            target=tex2Dlod(LinearZ,float4(pos,0,0)).r;
            float depth=1/(invStart+slope*hit);
            float dist=reach*(hit/lengthPx)*depth/end.z;
            float2 border=min(pos,1-pos);
            float confidence=saturate(min(border.x,border.y)*16)*saturate(4*(1-dist/Camera.w))*
                DepthWeight(target,depth)*saturate((hit-1)*.25);
            // A crossing at a depth discontinuity can fail validation.
            // Keep marching instead of losing the rest of this ray.
            // Compare the actual depth texel center with the originating
            // plane. Sloped pavement can change Z substantially in two pixels.
            float3 candidate=float3((Snap(pos)-.5)*proj,1)*target;
            if (target>0 && dot(candidate-p,n)>bias && confidence>0) {
                rayLength=dist;
                return HitColor(pos,target,m.a*dist/(depth*Camera.y*Pixel.y))*confidence;
            }
        }
        prev=t;
        prevZ=rayZ;
        prevSurface=surface;
    }
    return 0;
}

sampler2D Reflected : register(s2);
sampler2D Distance : register(s3);
sampler2D NativeZ : register(s4);

// Suppress mixing different reflected layers. A miss is a zero-confidence
// sample and participates in the silhouette filter on its own receiver.
float Agreement(float a,float b) {
    if (min(a,b)<=0) return 1;
    float ratio=min(a,b)/max(a,b);
    return ratio*ratio;
}
float Sigma(float roughness,float travel,float z) {
    // Project the reflection cone back to the receiver. Limit the spatial
    // filter to the previous wide-kernel budget. HitColor handles the source footprint.
    return min(roughness/(90*Pixel.w),roughness*travel/(8*z*Camera.y*Pixel.w));
}
// Filter premultiplied radiance and confidence together. A missed ray on
// this surface contributes zero, while a different surface contributes no weight.
float4 BlurReflection(float2 uv:TEXCOORD0):COLOR0 {
    float4 m=tex2D(Mask,Snap(uv));
    float z=tex2D(LinearZ,Snap(uv)).r;
    float4 total=tex2D(Reflected,uv);
    if (m.b<=0 || z<=0 || m.a==0) return total;
    float3 n=Decode(m.xy);
    float2 proj=Camera.xy*float2(2,-2);
    float3 p=float3((Snap(uv)-.5)*proj,1)*z;
    float2 axis=Settings.w==0 ? float2(Pixel.z,0) : float2(0,Pixel.w);
    float travel=tex2Dlod(Distance,float4(uv,0,0)).r;
    float sigma=Sigma(m.a,travel,z);
    // Preserve the old 4..12 texel reach. Evaluate adjacent texels separately
    // so depth and normal rejection happen before interpolation. Fractional
    // support fades in the outer pair without resampling the inner taps.
    float maxSigma=m.a/(90*Pixel.w);
    float support=clamp(2*(travel>0 ? sigma : maxSigma),4,12);
    int limit=int(ceil(support));
    float weights=1;
    [loop] for(int i=-limit;i<=limit;++i) {
        if (i==0) continue;
        float2 at=uv+axis*i;
        float2 q=Snap(at);
        float4 other=tex2Dlod(Mask,float4(q,0,0));
        float depth=tex2Dlod(LinearZ,float4(q,0,0)).r;
        float neighbor=tex2Dlod(Distance,float4(at,0,0)).r;
        float3 offset=float3((q-.5)*proj,1)*depth-p;
        float error=min(abs(depth-z),abs(dot(n,offset)));
        // On a miss use the donor's radius, so sharp contacts stay sharp.
        float radius=travel>0 ? sigma : neighbor>0 ? Sigma(m.a,neighbor,z) : maxSigma;
        float w=exp(-.5*i*i/max(radius*radius,1e-6));
        w*=saturate(support+1-abs(float(i)));
        w*=Agreement(travel,neighbor);
        w*=saturate(1-error/(.02*z))*saturate(10*(dot(n,Decode(other.xy))-.9));
        w*=(other.b>0 && depth>0 && other.a==m.a);
        total+=tex2Dlod(Reflected,float4(at,0,0))*w;
        weights+=w;
    }
    return total/weights;
}
float4 Tap(float2 at,float3 n,float z,float roughness,float travel,float weight,inout float weights) {
    float4 m=tex2Dlod(Mask,float4(Snap(at),0,0));
    float sampleZ=tex2Dlod(LinearZ,float4(Snap(at),0,0)).r;
    float4 value=tex2Dlod(Reflected,float4(at,0,0));
    float neighbor=tex2Dlod(Distance,float4(at,0,0)).r;
    float w=weight*saturate(1-abs(sampleZ-z)/(.02*z))*saturate(10*(dot(n,Decode(m.xy))-.9));
    w*=Agreement(travel,neighbor)*(m.b>0 && m.a==roughness);
    weights+=w;
    return value*w;
}
float4 ComposeReflection(float2 uv:TEXCOORD0,out float zOut:DEPTH):COLOR0 {
    float4 m=tex2D(Mask,uv);
    float z=tex2D(LinearZ,uv).r;
    // Match GTAO's near side of the pixel footprint on sloped MSAA surfaces.
    float center=tex2D(NativeZ,uv).r;
    float2 dx=float2(Pixel.x,0), dy=float2(0,Pixel.y);
    float sx=min(abs(tex2D(NativeZ,uv+dx).r-center),abs(tex2D(NativeZ,uv-dx).r-center));
    float sy=min(abs(tex2D(NativeZ,uv+dy).r-center),abs(tex2D(NativeZ,uv-dy).r-center));
    zOut=saturate(center-.5*(sx+sy));
    if (Settings.z==1) return float4(m.a,m.b,0,1);
    if (Settings.z==2) return m.bbbb;
    if (m.b<=0 || z<=0) return 0;
    float3 n=Decode(m.xy);
    float4 sum;
    // Equal pixel pitches mean one trace per native pixel. Do not
    // reconstruct from neighbors a second time after the spatial blur.
    [branch] if (all(Pixel.xy==Pixel.zw)) {
        sum=tex2Dlod(Reflected,float4(uv,0,0));
    } else {
        float2 cell=uv/Pixel.zw-.5, f=frac(cell);
        float2 a=(floor(cell)+.5)*Pixel.zw;
        float travel=tex2Dlod(Distance,float4(uv,0,0)).r;
        float weights=0;
        sum=Tap(a,n,z,m.a,travel,(1-f.x)*(1-f.y),weights);
        sum+=Tap(a+float2(Pixel.z,0),n,z,m.a,travel,f.x*(1-f.y),weights);
        sum+=Tap(a+float2(0,Pixel.w),n,z,m.a,travel,(1-f.x)*f.y,weights);
        sum+=Tap(a+Pixel.zw,n,z,m.a,travel,f.x*f.y,weights);
        sum/=max(weights,.001);
    }
    if (Settings.z==3) return float4(sum.rgb/max(sum.a,.001),1);
    if (Settings.z==4) return sum.aaaa;
    float3 eye=normalize(float3((uv-.5)*Camera.xy*float2(2,-2),1));
    float fresnel=pow(1-saturate(abs(dot(n,eye))),5);
    float strength=lerp(.2*Settings.x,Settings.w,fresnel);
    // sum.rgb is already premultiplied by confidence (sum.a). Apply
    // the same material and Fresnel weight to both exactly once.
    return sum*(strength*m.b);
}
