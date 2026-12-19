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

// Empty cells have an inverted range. Ignore sky when reducing mixed tiles.
float2 RangeAt(float2 uv) {
    float2 z=tex2D(LinearZ,uv).rg;
    if (Pixel.x>0) return z.x>0 ? z.xx : float2(1e30,0);
    return z;
}
float4 ReduceDepth(float2 uv:TEXCOORD0):COLOR0 {
    // Camera.xy is source pitch, Camera.zw is destination size.
    float2 q=(2*floor(uv*Camera.zw)+.5)*Camera.xy;
    float2 a=RangeAt(q), b=RangeAt(q+float2(Camera.x,0));
    float2 c=RangeAt(q+float2(0,Camera.y)), d=RangeAt(q+Camera.xy);
    return float4(min(min(a.x,b.x),min(c.x,d.x)),max(max(a.y,b.y),max(c.y,d.y)),0,1);
}
sampler2D Z2 : register(s3);
sampler2D Z4 : register(s4);
sampler2D Z8 : register(s5);
sampler2D Z16 : register(s6);
sampler2D Z32 : register(s7);
sampler2D Z64 : register(s8);
sampler2D Z128 : register(s9);
float2 TileRange(float2 cell,float size) {
    float2 dims=ceil(round(1/Pixel.xy)/size);
    float4 at=float4((cell+.5)/dims,0,0);
    [branch] if (size<=2) return tex2Dlod(Z2,at).rg;
    [branch] if (size<=4) return tex2Dlod(Z4,at).rg;
    [branch] if (size<=8) return tex2Dlod(Z8,at).rg;
    [branch] if (size<=16) return tex2Dlod(Z16,at).rg;
    [branch] if (size<=32) return tex2Dlod(Z32,at).rg;
    [branch] if (size<=64) return tex2Dlod(Z64,at).rg;
    return tex2Dlod(Z128,at).rg;
}
// An integer percentage leaves the high bit free for the metal flag.
float4 SceneryRoughness : register(c4);
bool StandardSSR(float a) { return a>100.5/255 && a<103.5/255; }
float Roughness(float a) {
    if (StandardSSR(a)) {
        float r=a<101.5/255 ? SceneryRoughness.x : a<102.5/255 ? SceneryRoughness.y : SceneryRoughness.z;
        return round(round(r*100)*2.55)/255;
    }
    // Preserve the original UNORM8 blur footprint at thin silhouettes.
    float percent=round(a*255)-128*step(.5,a);
    return round(percent*2.55)/255;
}
float3 Decode(float2 rg) {
    float2 f=rg*2-1;
    float3 n=float3(f,1-dot(abs(f),1));
    n.xy-=float2(f.x>=0 ? 1 : -1,f.y>=0 ? 1 : -1)*saturate(-n.z);
    return normalize(n);
}
// Use a fixed native pixel per trace cell. Even extents choose the second
// pixel, odd extents start at the first so the final cell stays in bounds.
float4 Grid : register(c3); // xy native stride, zw first native pixel index
float2 Receiver(float2 at) {
    return (floor(at/Pixel.zw)*Grid.xy+Grid.zw+.5)*Pixel.xy;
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
    uv=Receiver(uv);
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
    float pixels=stop*lengthPx;
    float invStart=1/origin.z, slope=(1/end.z-invStart)/lengthPx;
    float2 stepUV=delta/lengthPx;
    float prev=1, prevZ=1/(invStart+slope);
    float direction=dir.z>=0 ? 1 : -1;
    float2 stepPx=stepUV/Pixel.xy;
    float2 invStep=1/max(abs(stepPx),1e-8);
    float size=1, visits=0;
    float4 found=0;
    [loop] for (int i=0;i<128;++i) {
        if (prev>=pixels || visits>=Settings.y) break;
        visits+=1;
        float t=min(pixels,prev+1);
        if (size>1) {
            // Only skip samples inside this tile. Stop short of an exact
            // boundary so the next tile always gets a chance to intersect.
            float2 at=(uv+stepUV*t)/Pixel.xy;
            float2 cell=floor(at/size);
            float2 local=at-cell*size;
            float2 exitPx=lerp(local,size-local,step(0,stepPx))*invStep;
            float last=min(pixels,t+max(0,ceil(min(exitPx.x,exitPx.y))-1));
            float lastZ=1/(invStart+slope*last);
            float2 bounds=TileRange(cell,size);
            if (max(prevZ,lastZ)<bounds.x || min(prevZ,lastZ)>bounds.y) {
                prev=last;
                prevZ=lastZ;
                size=min(128,size*2);
            } else size*=.5;
        } else {
            float surface=tex2Dlod(LinearZ,float4(uv+stepUV*t,0,0)).r;
            float rayZ=1/(invStart+slope*t);
            // Only a native-resolution crossing can contribute a hit.
            if (surface>0 && (rayZ-surface)*direction>=0 && (surface-prevZ)*direction>=0) {
                // The final interval is at most one pixel. Solve for this
                // layer in reciprocal depth, then validate the actual texel.
                float hit=t;
                if (abs(slope)>1e-10) hit=clamp((1/surface-invStart)/slope,prev,t);
                float2 pos=uv+stepUV*hit;
                float target=tex2Dlod(LinearZ,float4(pos,0,0)).r;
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
                    found=float4(pos,target,confidence);
                    rayLength=dist;
                    break;
                }
            }
            prev=t;
            prevZ=rayZ;
            if (prev>=5) size=2;
        }
    }
    if (found.w>0) {
        if (Settings.z==6) return float4(visits/Settings.y,1,0,1);
        return HitColor(found.xy,found.z,Roughness(m.a)*rayLength.x/(found.z*Camera.y*Pixel.y))*found.w;
    }
    if (Settings.z==6) return prev<pixels ? float4(1,0,0,1) : float4(0,0,visits/Settings.y,1);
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
    float4 m=tex2D(Mask,Receiver(uv));
    float z=tex2D(LinearZ,Receiver(uv)).r;
    float4 total=tex2D(Reflected,uv);
    if (m.b<=0 || z<=0 || Roughness(m.a)==0) return total;
    float3 n=Decode(m.xy);
    float2 proj=Camera.xy*float2(2,-2);
    float3 p=float3((Receiver(uv)-.5)*proj,1)*z;
    float2 axis=Settings.w==0 ? float2(Pixel.z,0) : float2(0,Pixel.w);
    float travel=tex2Dlod(Distance,float4(uv,0,0)).r;
    float sigma=Sigma(Roughness(m.a),travel,z);
    // Preserve the old 4..12 texel reach. Evaluate adjacent texels separately
    // so depth and normal rejection happen before interpolation. Fractional
    // support fades in the outer pair without resampling the inner taps.
    float maxSigma=Roughness(m.a)/(90*Pixel.w);
    float support=clamp(2*(travel>0 ? sigma : maxSigma),4,12);
    int limit=int(ceil(support));
    float weights=1;
    [loop] for(int i=-limit;i<=limit;++i) {
        if (i==0) continue;
        float2 at=uv+axis*i;
        float2 q=Receiver(clamp(at,.5*Pixel.zw,1-.5*Pixel.zw));
        float4 other=tex2Dlod(Mask,float4(q,0,0));
        float depth=tex2Dlod(LinearZ,float4(q,0,0)).r;
        float neighbor=tex2Dlod(Distance,float4(at,0,0)).r;
        float3 offset=float3((q-.5)*proj,1)*depth-p;
        float error=min(abs(depth-z),abs(dot(n,offset)));
        // On a miss use the donor's radius, so sharp contacts stay sharp.
        float radius=travel>0 ? sigma : neighbor>0 ? Sigma(Roughness(m.a),neighbor,z) : maxSigma;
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
// Quadratic B-spline weights are continuous across trace-cell boundaries.
float2 Kernel(float2 d) {
    float2 inner=.75-d*d;
    float2 outer=max(1.5-abs(d),0);
    return lerp(inner,.5*outer*outer,step(.5,abs(d)));
}
float4 Reconstruct(float2 uv,float3 n,float z,float roughness) {
    float2 grid=(floor(uv/Pixel.xy)-Grid.zw)*.5;
    float2 closest=floor(grid+.5);
    float2 proj=Camera.xy*float2(2,-2);
    float3 p=float3((uv-.5)*proj,1)*z;
    float4 sum=0;
    float weights=0, travel=0;
    // Visit the nearest sample first. A different receiver must not supply
    // a reference travel distance, even if it has a valid reflection.
    [loop] for (int i=0;i<9;++i) {
        int k=i==0 ? 4 : i<=4 ? i-1 : i;
        float2 cell=closest+float2(k%3,k/3)-1;
        float2 wxy=Kernel(cell-grid);
        float2 at=(cell+.5)*Pixel.zw;
        float2 q=Receiver(clamp(at,.5*Pixel.zw,1-.5*Pixel.zw));
        float4 other=tex2Dlod(Mask,float4(q,0,0));
        float depth=tex2Dlod(LinearZ,float4(q,0,0)).r;
        float3 offset=float3((q-.5)*proj,1)*depth-p;
        float error=min(abs(depth-z),abs(dot(n,offset)));
        float w=wxy.x*wxy.y*saturate(1-error/(.02*z))*saturate(10*(dot(n,Decode(other.xy))-.9));
        w*=(other.b>0 && depth>0 && other.a==roughness);
        float neighbor=tex2Dlod(Distance,float4(at,0,0)).r;
        if (i==0 && w>0) travel=neighbor;
        w*=Agreement(travel,neighbor);
        weights+=w;
        sum+=tex2Dlod(Reflected,float4(at,0,0))*w;
    }
    return sum/max(weights,.001);
}
float ReflectionDepth(float2 uv) {
    // Match GTAO's near side of the pixel footprint on sloped MSAA surfaces.
    float center=tex2D(NativeZ,uv).r;
    float2 dx=float2(Pixel.x,0), dy=float2(0,Pixel.y);
    float sx=min(abs(tex2D(NativeZ,uv+dx).r-center),abs(tex2D(NativeZ,uv-dx).r-center));
    float sy=min(abs(tex2D(NativeZ,uv+dy).r-center),abs(tex2D(NativeZ,uv-dy).r-center));
    return saturate(center-.5*(sx+sy));
}
samplerCUBE Environment : register(s5);
sampler2D Brdf : register(s6);
float4 WorldX : register(c5);
float4 WorldY : register(c6);
float4 WorldZ : register(c7);
sampler2D Visibility : register(s7);
sampler2D BaseColor : register(s8);
samplerCUBE PreviousEnvironment : register(s9);
float4 FilteredHit(float2 uv,float3 n,float z,float rough) {
    [branch] if (all(Pixel.xy==Pixel.zw)) return tex2Dlod(Reflected,float4(uv,0,0));
    return Reconstruct(uv,n,z,rough);
}
float4 ScreenReflection(float4 hit,float weight,float nv,float strength,float grazing) {
    // RGB is already premultiplied by confidence. Weight both together.
    return hit*(weight*lerp(.2*strength,grazing,pow(1-saturate(nv),5)));
}
float4 EnvironmentSpecular(float2 uv:TEXCOORD0,out float zOut:DEPTH):COLOR0 {
    zOut=ReflectionDepth(uv);
    float4 m=tex2D(Mask,uv);
    float z=tex2D(LinearZ,uv).r;
    if (m.b<=0 || z<=0) return 0;
    float3 n=Decode(m.xy);
    float3 eye=normalize(float3((uv-.5)*Camera.xy*float2(2,-2),1));
    float4 hit=0;
    [branch] if (Settings.y>0) hit=FilteredHit(uv,n,z,m.a);
    [branch] if (StandardSSR(m.a)) {
        if (Settings.z>0) return 0;
        return ScreenReflection(hit,m.b,abs(dot(n,eye)),WorldX.w,WorldZ.w);
    }
    float3 r=reflect(eye,n);
    float3 world=r.x*WorldX.xyz+r.y*WorldY.xyz+r.z*WorldZ.xyz;
    float nv=saturate(abs(dot(n,eye)));
    float rough=Roughness(m.a);
    float2 lookup=(float2(rough,sqrt(1-nv))*63+.5)/64;
    float2 ab=tex2Dlod(Brdf,float4(lookup,0,0)).xy;
    float f0=m.a>.5 ? .9 : .04;
    float response=saturate(lerp(ab.y,ab.x,f0));
    float3 probe=texCUBElod(Environment,float4(world,rough*Camera.w)).rgb;
    float3 radiance=probe*probe;
    [branch] if (WorldY.w<1) {
        float3 prior=texCUBElod(PreviousEnvironment,float4(world,rough*Camera.w)).rgb;
        radiance=lerp(prior*prior,radiance,WorldY.w);
    }
    // Fade only baked radiance, reaching zero twenty degrees below the horizon.
    radiance*=1-smoothstep(0,0.34202014,-world.y);
    // SSR is premultiplied in display space. Decode each source before mixing.
    float3 screen=saturate(hit.rgb/max(hit.a,.001));
    float3 incoming=lerp(radiance*Settings.x,screen*screen,hit.a);
    float ao=1-Settings.w*(1-tex2Dlod(Visibility,float4(uv,0,0)).r);
    float occlusion=saturate(pow(max(nv+ao,0),exp2(-16*rough-1))-1+ao);
    float3 indirect=incoming*(response*occlusion*m.b);
    if (Settings.z>0) return float4(sqrt(indirect),0);
    float3 base=tex2Dlod(BaseColor,float4(uv,0,0)).rgb;
    // Keep native MSAA sample differences while adding linear-light energy.
    float3 lit=sqrt(base*base+indirect);
    return float4(max(lit-base,0),0);
}
float4 ComposeReflection(float2 uv:TEXCOORD0,out float zOut:DEPTH):COLOR0 {
    float4 m=tex2D(Mask,uv);
    float z=tex2D(LinearZ,uv).r;
    zOut=ReflectionDepth(uv);
    if (Settings.z==1) return float4(Roughness(m.a),m.b,0,1);
    if (Settings.z==2) return m.bbbb;
    if (Settings.z==6) return tex2Dlod(Reflected,float4(uv,0,0));
    if (m.b<=0 || z<=0) return 0;
    float3 n=Decode(m.xy);
    float4 sum=FilteredHit(uv,n,z,m.a);
    if (Settings.z==3) return float4(sum.rgb/max(sum.a,.001),1);
    if (Settings.z==4) return sum.aaaa;
    float3 eye=normalize(float3((uv-.5)*Camera.xy*float2(2,-2),1));
    return ScreenReflection(sum,m.b,abs(dot(n,eye)),Settings.x,Settings.w);
}
