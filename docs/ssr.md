# Screen-space reflections

[Documentation](README.md)

[Debug views](diagnostics.md#screen-space-reflections) · [Graphics.ini](../Graphics.ini)

Set Enabled=0 in [SSR] and restart to disable reflections.

| Setting | Default | Meaning |
| --- | ---: | --- |
| FullResolution | 0 | 0 traces at half width and height, 1 traces at native scene resolution |
| Strength | 50 | Face-on response is one fifth of this percentage (10% by default) |
| GrazingStrength | 50 | Independent response at grazing angles, percent |
| Roughness | 40 | Plastic including minifigures, percent |
| PolishedMetal | 10 | Metallic shaders without a noise sampler, percent |
| BrushedMetal | 55 | Metallic shaders with a noise sampler, percent |
| MaxDistance | 40 | Maximum ray length in world units, 1 to 1024 |
| Quality | 2 | 1, 2 and 3 allow up to 32, 64 and 128 tile or pixel visits respectively |
| SSR (Debug.ini) | 0 | 0 normal, 1 roughness in red and weight in green, 2 mask, 3 hit color, 4 confidence, 5 weighted contribution, 6 traversal cost |

A fifth-power Fresnel curve blends the two endpoints before material, fog and
confidence weighting. Set GrazingStrength equal to Strength to restore the
previous curve. Use Enabled=0 to turn off both endpoints.

## Materials

All percentages accept 0 to 100. The 99 plastic shader pairs use authored
normals. The four dual-UV minifig pairs use full plastic weight because
their overlay alpha controls tint. Where LU uses darkSampler alpha for
reflections, it still scales the material response from 35% to 100%.

The loose minifig_ks.dds and the distinct 512×512 DXT5 map captured on
minifigs use full plastic weight for SSR. The mod matches the
base mip by SHA-256 and caches the result on the texture. Other maps,
including cape_cloth_gloss.dds, retain their alpha response. Ctrl+F12 records
matches in stockMinifigGloss and the first observation of each map in
glossInfo (size, format, pool, usage and SHA-256). The draw trace also
records shader eligibility, material scale, fog state and ssrWeight.
This weight is a material probe before per-pixel masking and fog attenuation.

Starbase 3001 uses equal linear fog distances of 1000. Lighting replay
treats equal positive endpoints as a hard cutoff. Surfaces closer than
the cutoff remain eligible for SSR. Reversed ranges are still rejected.

Specular RGB remains independent. The 22 metallic pairs use normals in TEXCOORD2, 3 or 4.
The metallic finish is inferred from the noise sampler. The client supplies
no explicit finish label. The original cubemap remains visible on a miss.

## Depth tracing

After opaque lighting, the mod replays reflective materials against the
single-sample scene depth and resolves the shaded color.

SSR builds seven levels of minimum and maximum linear depth, covering
2×2 through 128×128 native pixels. Empty sky contributes no depth.
After four single-pixel steps near contact, rays skip tiles whose depth
ranges cannot intersect the ray. Overlapping tiles are subdivided until
a native pixel can be tested. Rays solve crossings in reciprocal depth
and continue after a rejected candidate. Each frame uses only its own
depth and color.

Rays start a quarter pixel above the receiver along the camera-facing normal,
scaled to view depth. A candidate must cross scene depth and lie above the
original surface plane.

## Filtering and reconstruction

Each trace writes travel distance to an R32F target at trace resolution alongside
premultiplied color and confidence.

Each hit uses four full-resolution color samples weighted by bilinear position and agreement with the hit depth. For wider
footprints, eight surrounding samples estimate how much of the reflection
cone reaches that layer. Other depths reduce coverage without contributing
color. The separable spatial filter then blurs reflections according to
roughness and ray length. Short rays
keep contact detail. At 1080p the spatial filter caps its standard deviation
at 3 pixels for 25% plastic. Both blur and upsampling favor matching receivers
and weight valid hits by the squared ratio of shorter to longer ray length.
Misses carry zero confidence so reflection silhouettes can still soften.

Each blur pass samples every texel within its radius, up to 12 trace pixels
on either side. The outer pair gains weight continuously as the radius grows.
Each sample passes the receiver and hit checks before its color contributes.

At half resolution, each ray starts on a consistent native pixel within its
2×2 cell. Odd dimensions include both endpoints. The blur and final composite
use the same sample positions. A 3×3 quadratic B-spline reconstructs color
and confidence together. Samples on a slope can agree with the receiving
plane even when their depths differ. Normal and roughness checks limit
mixing across edges. Only a compatible nearest sample supplies the reference
ray length.

FullResolution=1 traces and filters one reflection per scene pixel and skips
upsampling. Quality still controls the step budget. The sample INI retains
half-resolution tracing and 40% plastic roughness.

## Compositing

SSR blends the shaded scene (including LU's cubemap) toward reflected color.
The blend weight combines Fresnel strength, material weight, fog visibility
and hit confidence. Dark reflections can darken bright receivers. A miss
preserves the underlying sample. SSR view 5 isolates weighted reflected color
before blending with the scene.
The final depth test protects foreground samples. SSR works with GTAO off.

Only visible depth from the supported geometry replay can produce hits.
Offscreen surfaces, transparent particles and hidden geometry cannot provide
reliable reflections. Thin surfaces can pop, and the filtered source can
pick up nearby colors across silhouettes. The debug views run at scene end
with other lighting replays suppressed, so hit colors may differ from normal.
