# LU Graphics technical reference

See [INSTALL.txt](INSTALL.txt) for the Windows mod package and LUGraphics setup.
On 2026-12-16 the owner requested “commit then proceed with the next thing”
after light presets. The settings module reads startup defaults once. Each device
keeps its own hotkey state and view overrides. The proxy applies trace requests
at the frame boundary, while the inspector checks Ctrl+P during picking.

The client loads the 32-bit Direct3D 9 proxy beside `legouniverse.exe` automatically.
On 2026-12-16 the owner requested “Let's have them enabled by default” for
SSR and local lights. Both are enabled in the supplied Graphics.ini.
On 2026-12-16 the owner added “ambient specular, gtao, and directional shadows should start enabled”.
The supplied settings enable all three with category-based directional shadows.

Set `Samples` under `[MSAA]` to 0 (native), 2 or 4 and restart. Missing MSAA settings
default to 4. Unrecognized values disable MSAA. If the adapter cannot support the
requested color and depth samples, rendering stays native. See INSTALL.txt for removal. Installing another d3d9.dll in the same folder would replace it.

## Settings and diagnostics

On 2026-12-16 the owner approved the settings cleanup with “Go ahead”.
LightingSettings groups GTAO, directional shadows, ambient specular, SSR and
local lights as peers. ViewSelection stores the render view and the numbered
SSR or light preview. The renderer derives a copy for each scene so debug
views and character select leave gameplay toggles intact. Numeric render
view IDs in draw traces retain their existing values.

On 2026-12-16 the owner requested “No mode. I don't want this kind of mode anymore.”
and “just simple standardized comments that show the options you have, like Filter PCF/PCSS”.
Use [Graphics.ini](Graphics.ini) for effects and [ShadowCasters.ini](ShadowCasters.ini)
for exclusions and caster groups. All switches use 0 or 1. The built-in effect
defaults match the shipped settings.

Copy the optional [Debug.ini](Debug.ini) beside Graphics.ini for development.
The ZIP omits this file. With no file, shortcuts work, normal color is shown,
and logging is off. Under [Debug], Hotkeys=0 disables shortcuts except Ctrl+0.
Startup views work independently of shortcuts. Choose one nonzero view and
restart. Under [Logging], Capture and LogObjects control trace files.

## Runtime comparison

On 2026-12-15 the owner requested a “global debug toggle that simply toggles the entire mod on and off”.
With the game focused, press **Ctrl+0** (top row) to switch to vanilla rendering
on the next frame. Press again to restore the current effects, runtime tweaks
and debug view. No debug setting is required. The switch bypasses MSAA, bloom,
GTAO, color bleed, ambient specular, directional shadows and circle suppression.
It ends any graphics trace in progress. The proxy stays loaded, leaves the INI
unchanged and starts enabled again at launch.

## Frame coordination

On 2026-12-16 the owner approved separating frame coordination from Bloom
with “Go ahead”. Each device owns a renderer. It tracks scene color and depth,
shares shader identities across lighting, emission and tracing, and handles
scene boundaries. A frame can contain multiple scenes.

Lighting can finish before the first transparent draw. Bloom continues
collecting emitters until the scene closes. Cancelling a scene clears both
queues without publishing a partial replay. Device reset releases the renderer
and its cached shader references.

### Shared geometry replay

On 2026-12-16 the owner approved separating geometry capture from GTAO
with “Go ahead”. The renderer selects capture options when the scene opens.
GeometryReplay records compatible indexed draws, their material and binding
state, and the camera used for replay. Shadows, ambient specular, local lights,
SSR and GTAO share that capture. The caster inspector can replay a scene with
no receivers. An incomplete capture is discarded for every pass that uses it.

### Lighting passes

On 2026-12-16 the owner approved separating lighting passes from GTAO
with “Go ahead”. The lighting coordinator saves and restores device state.
It runs surface replay, directional shadows, ambient specular, local lights,
GTAO with optional color bleed, then SSR. Debug views can exit early.

Each pass owns its shaders and private textures. Shadows borrow the surface
coverage shader for depth draws. The passes share a scene copy which they
refresh at their own point in the frame. SSR reuses the raw visibility target
after GTAO finishes. Resizing or reaching the existing 120-frame idle limit
releases screen-sized textures together.

## World render targets

On 2026-12-15 the requested change was “Extend the scene detection to handle intermediate world targets like this.”

MSAA and lighting share the same full scene clear check. In addition to the
backbuffer, a full-resolution X8R8G8B8 render texture matching the backbuffer
with matching single-sample D24S8 depth can hold the world. The viewport and
clear must cover the entire target. Smaller auxiliary textures stay native.
On Nimbus Rock the mod finishes lighting and resolves into this texture
before LU switches targets. The next full backbuffer clear in the same frame
using that depth buffer starts LU’s own composite and skips the effects.
This is a render-state heuristic. It does not depend on zone IDs.

## Bloom

Bloom defaults to on, including when the INI or its bloom section is missing.
Set `Enabled=0` under `[Bloom]` and restart to disable it independently of MSAA.
The mod recognizes 16 authored emission shader pairs from the 1.10.64 world
effect. Regular emission uses a multiplier of 1 and SuperEmissive uses 15.
Recognized unlit surfaces contribute up to their full resolved RGB, weighted
by visible coverage and brightness. Authored emission takes priority at shared
pixels. Both sources use the same blur. Ordinary lit surfaces and UI are excluded.
Opaque, stable indexed geometry can contribute brick, vertex, texture and tinted
texture colors. Blended, cutout, fading and streaming draws are skipped.

The renderer replays eligible draws against scene depth, resolves the FP16
emission buffer and applies a separable Gaussian blur at full, half, quarter
and eighth resolution. It combines the four scales before UI, depth clears,
target changes or scene end while the original depth buffer is still available. It supports native, 2x and 4x samples. An interrupted scene,
unsupported target or overflow of the preview's 256-draw budget skips bloom.
The renderer allocates bloom targets on demand and releases them after 120 idle
frames or a device reset. The SDK compiles the shaders into the DLL at build time.

### Inspect bloom sources

With bloom enabled, set Bloom=1 in Debug.ini to start in the source view.
Press **Ctrl+F9** to toggle between that view and normal bloom.

The view shows coverage after depth testing and MSAA resolve, before blur.

- Green marks positive authored emission and takes priority.
- Blue marks recognized unlit geometry at or below the brightness threshold.
- Yellow marks unlit sources above it. The strongest
  resolved scene RGB channel drives a smoothstep from 0.75 to 1.0 so saturated
  lights qualify. Brighter yellow indicates a stronger response.
- Dim gray covers everything else in the captured scene. Later draws including
  UI keep their colors. A fully colored scene may mean the pass was skipped.

The renderer checks the 15 distinct Basic NoLighting shader pairs and two
LEGOPPLighting NL pairs from 1.10.64. The same stable opaque geometry rules
apply. Particles, blended and alpha-tested draws are excluded.
Basic_NoLighting_VertColor also matches GrayBubble_Ghost. Color from overlapping
effects can affect the resolved brightness. Debug and normal rendering share the brightness gate.

## Point lights, spotlights and area lights

On 2026-12-15 the owner requested “Attach a blue point light to the Knight rank 3 greatsword”
and “Whether a light excludes unlit shaders should be something the light itself decides”.
The owner approved one namespace for nodes and emitters with “yes sounds good, go ahead and do it”.

Keep Lights.ini and Data/Emitters.tsv under mods/LUGraphics with Graphics.ini. Set Enabled=0 under [Lights] and restart to disable local lights.
Each section of Lights.ini defines one light per
matching live render object. Multiple sections can use the same target.

### Reusable light presets

On 2026-12-16 the owner suggested “I would consider making each light preset its own file”.
Each shared light has one INI under `mods/LUGraphics/Presets/`. Use a single
`[Preset]` section and the same settings as an inline light, including Color.
Keep Target in Lights.ini. Presets cannot reference other presets.

For example, [NimbusPathLight.ini](Presets/NimbusPathLight.ini) defines the
shared path bulb. This placement in Lights.ini changes the intensity for just
one bulb.

```ini
[BrickAnnexGround01]
Preset=NimbusPathLight
Target=7309/S72__Glow
Offset=-47.031,17.214,17.502
Intensity=1.1
```

Use the filename without its extension. Names are case-insensitive and accept
letters A-Z, digits, underscores and hyphens. Local fields override shared values
regardless of key order. Omit Preset for a standalone light. Edit
[NimbusLamppost.ini](Presets/NimbusLamppost.ini) to adjust all matching posts.
Ctrl+Shift+L reloads placements and referenced files together. If one fails,
the previous lights stay active. Check `Logs/LU-Lights.log` for the error.

### Placement and targeting

On 2026-12-15 the owner asked to “disable our lights when in the front-end/character select”.
All local lights and their debug views are gameplay-only.
When LUGraphics reports the front end, the renderer skips them even if equipped
items still have live transforms. Entering gameplay restores the current light
and debug settings. If the scene is unknown, the renderer keeps gameplay behavior.

```ini
[KnightGreatsword3]
Type=Point
Target=7393/knight_lvl3_sword
Color=48,128,255
Intensity=2.0
Range=12
DrawDistance=160
Radius=0.5
AffectUnlit=1

[BrickAnnexEntrance]
Type=Spot
Target=7309/ASSEMBLY_BUILDING_LOC
Offset=-17.18,18.48,9.31
Direction=0,-1,0
Color=80,160,255
Intensity=1152
Range=22
InnerAngle=20.25
OuterAngle=33.75
Radius=0.5
DrawDistance=160
AffectUnlit=0
```

On 2026-12-16 the owner requested “let's remove the space marauder light”.
Type defaults to Point.

For Type=Spot, Direction is a nonzero vector in attachment space (default 0,0,1).
The renderer rotates it with the selected node or emitter and normalizes it.
InnerAngle and OuterAngle are full cone widths in degrees, defaulting to 30 and 50.
Use 0 <= InnerAngle < OuterAngle <= 180. Both diffuse and specular stay at full
angular strength inside the inner cone and fade smoothly in cosine space to zero
at the outer edge. Omit all three cone fields for point lights.

On 2026-12-15 the owner confirmed “WindowLight is just the name of that light, and Area is its type.”
The section name is arbitrary. On 2026-12-15 the owner requested “Go ahead and add the Red Blocks light to LU-Lights.ini so I can test it in game.”
The shipped panel sits under the ceiling above the Red Blocks vendor racks in Nimbus Station.

```ini
[RedBlocksVendor]
Type=Area
Target=4897/S01__Walkway_32
Offset=-113.286636,8.915568,39.883587
Direction=0,-1,0
Up=-0.238342,0,-0.971181
Width=3.98
Height=11.14
Color=255,255,255
Intensity=0.5
Range=14
DrawDistance=160
TwoSided=0
AffectUnlit=0
```

Type=Area emits from a rectangle centered at Offset. Direction (default +Z)
is the local face normal. Up (default +Y) sets the height axis. The renderer
projects Up onto the panel plane and normalizes both axes. Choose nonzero,
nonparallel vectors. Positive Width and Height are required full dimensions
in world units. Both axes follow the node or emitter rotation. A panel keeps
its dimensions when the attachment scales. Omit Radius and cone angles.
TwoSided=0 lights only the face pointing along Direction. Set it to 1 for both.

Range fades from the nearest point on the rectangle. DrawDistance still uses
the center. Intensity controls brightness per unit area, so larger panels can
deliver more light. Start low and increase while checking the combined view.
The emitter itself is invisible. It adds no shadow, projected image or visible beam.

Use a bare LOT for the root or LOT/name for a case-insensitive NIF node
or attached VFX emitter. An ambiguous name skips that light on that object.
Ctrl+P in the Ctrl+F7 inspector lists candidate targets for known LOTs.
Offset defaults to 0,0,0 in local XYZ units and follows the selected transform,
including emitter rotation and the live node's scale. Color uses 0–255 RGB.
Intensity defaults to 1. Range (default 12) and Radius (default 0.5) are positive
world distances. Light fades smoothly to zero at Range. Radius limits inverse
square intensity close to the origin. AffectUnlit defaults to 0. Set it to 1
for a light that also illuminates unlit-style opaque world surfaces.

On 2026-12-16 the owner requested “an Affect Terrain flag on our lights”.
AffectTerrain defaults to 1 for point, spot and area lights. Set AffectTerrain=0
to skip stock terrain surfaces while keeping nearby characters, props and
brick paths eligible. AffectUnlit applies independently. The Brick Annex
ground lights use both exclusions.

On 2026-12-15 the owner requested “The fade in/fade out should be the last 20% of its render distance”.
DrawDistance measures camera-to-emitter distance in world units. The example
uses 160 to match the gameplay shadow distance. It stays at full power
through 128, smoothly reaches half power at 144, and skips the light's
geometry replay at 160 and beyond. Range stays fixed throughout the fade.
Omit DrawDistance or set it to 0 for unlimited draw distance.

Ctrl+L toggles lighting. Ctrl+Y cycles the views below. Lights in Debug.ini selects the startup view.

| Lights | View |
| --- | --- |
| 0 | Normal scene |
| 1 | Point range circles, spotlight cones or panel outlines with emission arrows |
| 2 | Diffuse only |
| 3 | Specular only |
| 4 | Combined light contribution |
| 5 | Coverage, 25% gray per light up to white |

The depth-equal replay adds light before GTAO and SSR. It uses authored
plastic colors and normals where available, with the shaded scene color
as a diffuse approximation for other materials. Plain surfaces reconstruct
normals from scene depth. Point and spot specular use Blinn-Phong, the plastic highlight
default exponent, and the material's specular response including mapped RGB
where supported. Rectangles integrate diffuse and GGX specular using linearly transformed
cosines (LTC) with a spherical-cap approximation for horizon clipping. They use
the same gloss masks and read Roughness, PolishedMetal and BrushedMetal from
[SSR] even when reflections are off. The two 64×64 lookup tables are embedded
in the DLL and uploaded only on demand. Ship third_party/ltc/LICENSE and
third_party/ltc/SOURCE.txt with the DLL. See [Heitz, Dupuy, Hill and Neubelt,
Real-Time Polygonal-Light Shading with Linearly Transformed Cosines (2016)](https://eheitzresearch.wordpress.com/415-2/)
and the [reference data](https://github.com/selfshadow/ltc_code/tree/31e5e96b54f98f33098f8503003119ba2231a1c6/fit/results).
Local lights have no shadow maps. There is one geometry replay
per visible light. Frustum culling skips invisible lights and a scissor rectangle limits shading to projected bounds.

To rebuild the emitter catalog, run
`python tools/build_emitters.py <cdclient.sqlite> <client-res-directory>`
from the repo root. The generator follows the six RenderComponent effect slots
to attached create effects, reads their named transforms under forkp/effects
and records the optional parent bone. Runtime-only scripted effects and missing
or malformed transforms are outside this catalog.

## Screen-space reflections

On 2026-12-15 the owner requested “25% for plastic. Polished metal, let's do 10%.”
On 2026-12-15 the owner requested “Let's try the Fresnel-weighted blend you suggested.”

Set Enabled=0 in [SSR] and restart to disable reflections.
**Ctrl+R** toggles only SSR. **Ctrl+T** cycles through the six isolated views
and back to normal. Ctrl+0 still bypasses the entire mod.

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

On 2026-12-15 the owner reported "I'm not seeing the blur" and
"characters are barely receiving SSR" and approved all three changes.

On 2026-12-15 the owner requested “Start with 75% grazing strength and make it configurable in the ini.”
A fifth-power Fresnel curve blends the two endpoints before material, fog and
confidence weighting. Set GrazingStrength equal to Strength to restore the
previous curve. Use Enabled=0 to turn off both endpoints.

On 2026-12-15 the owner requested “Give minifig plastic the full 100% response, preserve genuine reflection masks, and keep our Fresnel and roughness settings as they are.”

All percentages accept 0 to 100. The 99 plastic shader pairs use authored
normals. The four dual-UV minifig pairs use full plastic weight because
their overlay alpha controls tint. Where LU uses darkSampler alpha for
reflections, it still scales the material response from 35% to 100%.
On 2026-12-15 the owner approved texture identification with “Ok go ahead”.
The loose minifig_ks.dds and the distinct 512×512 DXT5 map captured on
Wonderland minifigs use full plastic weight for SSR. The mod matches the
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

After opaque lighting, the mod replays reflective materials against the
single-sample scene depth and resolves the shaded color.

On 2026-12-15 the owner requested “Let's do hierarchal depth tracing”.

SSR builds seven levels of minimum and maximum linear depth, covering
2×2 through 128×128 native pixels. Empty sky contributes no depth.
After four single-pixel steps near contact, rays skip tiles whose depth
ranges cannot intersect the ray. Overlapping tiles are subdivided until
a native pixel can be tested. Rays solve crossings in reciprocal depth
and continue after a rejected candidate. Each frame uses only its own
depth and color.

Ctrl+T view 6 shows hits in green, shading toward yellow as the search
gets more expensive. Blue shows completed misses, with brighter blue for
longer searches. Red marks rays that ran out of visits. Black indicates
pixels that did not start a search.

On 2026-12-15 the owner requested “Let's fix the self-intersection before touching compositing.”
Rays start a quarter pixel above the receiver along the camera-facing normal,
scaled to view depth. A candidate must cross scene depth and lie above the
original surface plane.

On 2026-12-15 the owner requested “distance-aware blur, better ray intersections, and hit-aware reconstruction.”
Each trace writes travel distance to an R32F target at trace resolution alongside
premultiplied color and confidence.

On 2026-12-15 the owner approved depth-aware reflection color filtering with
“Sounds good, go ahead”. Each hit uses four full-resolution color samples
weighted by bilinear position and agreement with the hit depth. For wider
footprints, eight surrounding samples estimate how much of the reflection
cone reaches that layer. Other depths reduce coverage without contributing
color. The separable spatial filter then blurs reflections according to
roughness and ray length. Short rays
keep contact detail. At 1080p the spatial filter caps its standard deviation
at 3 pixels for 25% plastic. Both blur and upsampling favor matching receivers
and weight valid hits by the squared ratio of shorter to longer ray length.
Misses carry zero confidence so reflection silhouettes can still soften.

On 2026-12-15 the owner requested “Commit cleanly here and then let's proceed with spatial filtering.”
Each blur pass samples every texel within its radius, up to 12 trace pixels
on either side. The outer pair gains weight continuously as the radius grows.
Each sample passes the receiver and hit checks before its color contributes.

On 2026-12-15 the owner requested “Yeah let's improve its reconstruction quality”.
At half resolution, each ray starts on a consistent native pixel within its
2×2 cell. Odd dimensions include both endpoints. The blur and final composite
use the same sample positions. A 3×3 quadratic B-spline reconstructs color
and confidence together. Samples on a slope can agree with the receiving
plane even when their depths differ. Normal and roughness checks limit
mixing across edges. Only a compatible nearest sample supplies the reference
ray length.

On 2026-12-15 the owner chose “Full resolution and 35% roughness” for a local trial.
FullResolution=1 traces and filters one reflection per scene pixel and skips
upsampling. Quality still controls the step budget. The sample INI retains
half-resolution tracing and 40% plastic roughness.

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

## Ambient specular

On 2026-12-15 the owner requested "Start with the ambient specular lobe as you described, with the configurable strength and exponent and its own debug view."

Under [AmbientSpecular] in Graphics.ini, set Enabled=0 and restart to disable the highlight. Strength is a percentage from 0 to 100 (default
25). Exponent is a positive integer up to 1024 (default 96). Larger exponents
tighten the highlight. Set AmbientSpecular=1 in Debug.ini to start in isolation.

- Ctrl+J shows only the added highlight on black, before GTAO. Press again to return.
- Ctrl+K toggles the contribution in the normal scene for a direct comparison.

The light mirrors the horizontal components of LU's sun and retains its
elevation. Its strength fades with the sun's horizontal length to avoid
doubling an overhead highlight. Each draw averages its own upper hemisphere
and ambient RGB, using the upper hemisphere alone where ambient is absent.
The largest stock specular channel scales the response. Fog, terrain scale
and supported emission masks attenuate it.

On 2026-12-15 the owner asked “LU has a minifigs shader with a specular map. Can we use that?”
and approved a “slightly tighter lobe” at exponent 96 with 25% strength.
The four stock darkSampler pixel shaders (eight rigid and skinned pairs)
multiply the extra highlight by the original map’s RGB at TEXCOORD0.
Alpha remains reserved for LU’s cubemap reflections. Ctrl+J uses the same
mask. Unmapped materials retain the uniform response. If a mapped texture
cannot be replayed safely, the extra highlight is skipped for that draw.

The extra pass replays eligible geometry at equal native depth after directional
shadows and before GTAO. It uses the stock vertex shader for skinning and
world normals. It works independently of bloom, shadows and GTAO.
Coverage is limited to the 88 audited world and equipment shader pairs with
the required normal and position outputs. Low, no-environment, unlit,
transparent and separate front-end shader variants are outside that set.

## Ground-truth ambient occlusion (GTAO)

The shipped Graphics.ini enables GTAO. Set `Enabled=0` under `[GTAO]`
and restart to disable it. Omitting the switch leaves it enabled.
GTAO runs before bloom, independently of MSAA and bloom. The bloom
diagnostic view bypasses GTAO.

On 2026-12-14 the project owner approved the single-replay design with
“Let's do it”. GTAO replays eligible geometry once into a full-resolution
INTZ depth buffer and a texture holding surface normals and receive weights.
On 2026-12-15 the owner asked “Can we increase GTAO radius? Maybe double what it is?”
The horizon pass uses a 1.3 view-unit radius for both occlusion and color bleed,
with the existing 96-pixel cap, four angular slices and five samples per side. A depth-aware 5x5 filter smooths the result.

On 2026-12-15 the owner reported "I feel like the GTAO is still not strong enough, and the color bleed isn't strong enough either".
An earlier Wonderland trial used `Strength=80` and `ColorBleed=75` under `[GTAO]`.
Strength controls darkening independently from bounce. It accepts 0 to 100
and defaults to 70. Restart after editing. Use `Enabled=0` to disable both passes.

The base composite multiplies shaded RGB by `1 - (Strength / 100) * weight * (1 - visibility)`
before bloom. This affects direct light, rim and reflections together.
Hardware depth testing protects nearer opaque geometry. Multiplicative
blending preserves individual MSAA samples. The replay is single-sampled,
so it can miss subpixel details.

On 2026-12-15 the owner reported “AO and possibly shadows are compositing through transparent meshes like particles”
and approved moving lighting ahead of transparency. Once receivers are queued,
the first depth-tested blend with depth writes off triggers directional
shadows, ambient specular and GTAO, including color bleed. The stock blended
skydome is exempt because opaque geometry can follow it. Depth-writing
cutouts remain in the opaque pass. Bloom and isolated diagnostic views keep
their original scene boundary. Without a qualifying blend, lighting also runs
at that boundary. Opaque geometry submitted after the transparent pass starts
will miss the lighting replay.

The 1.10.64 catalog contains 447 shader pairs. 388 can receive occlusion.
The vertex-lit Nexus Tower materials receive shadows. The reflective variant
provides a world normal. The other provides only a scalar in TEXCOORD1
and uses the plain receiver.
On 2026-12-15 the owner approved “Yes, protect bright pixels and keep glass excluded”.
The opaque Basic vertex-color shader used on Nexus Tower floors receives
shadows with the inverse bloom curve applied to its interpolated RGB.
The textured Basic variant used in Ninjago uses texture RGB multiplied
by vertex RGB, ignoring alpha on opaque draws. The strongest channel gives full reception through 0.75 and none at 1.0.
Ctrl+F7 shows eligibility before brightness weighting. Blended draws remain
excluded. The remaining depth-only materials include other unlit lights.
For 16 emissive pairs the receive weight falls with the emission control
and, where applicable, vertex alpha. This protection works with bloom off.

Unsupported targets, unavailable INTZ, missing camera data or more than
4096 eligible draws can leave a scene without GTAO. The replay skips
unknown materials, alpha tests, blending, clipping planes, dynamic geometry
and multiple vertex streams. Those objects cannot cast contact shadows.

On 2026-12-15 the project owner requested “Make sure you disable the gtao debug and do a clean commit.”
On 2026-12-16 the owner requested “color bleed on pls”. The package ships with
GTAO enabled, ColorBleed=100 to match Wonderland, and normal color rendering.

### Surface normals

On 2026-12-14 the project owner asked “Are we respecting smooth normals?”
and approved the change with “Go ahead”.

For 86 verified world and item shader pairs the stock vertex shader supplies
interpolated world normals through TEXCOORD1, including skinning. The coverage
pass transforms them into view space and packs them in the spare green and
blue channels. This respects split normals at authored hard edges. Other
pairs and missing normals use reconstructed normals. Geometric normals
still reject coplanar samples on all surfaces. The isolated view uses the
same normals as the final composite.

### Fresnel occlusion

For 47 verified world and item plastic pairs the single-sample replay also
writes the stock colored Fresnel term. It uses the existing vertex facing,
pigment, terrain scale and emission controls. Linear table fog is approximated
from view-space depth. Unsupported fog and unavailable texture data keep the
base composite. The ordinary MSAA scene retains its single color target.

For a receive weight of one, the base composite removes half of the calculated
occlusion from all lighting. Reverse-subtract blending removes the other half
from the reconstructed rim, per native sample. Reflections and direct highlights
keep their base weighting. This estimate can differ from the original rim in
clipped highlights. The denoiser reuses the geometric normal target so the
extra output fits in the existing full-resolution buffers.

### Multisampled MRT compatibility

On 2026-12-14 the project owner requested “Test multisampled MRT compatibility
and go ahead with the zero-replay implementation if it works.”

Build the optional Win32 probe with `cmake --build build --config Release --target mrt_probe`
and run `build/Release/mrt_probe.exe`. It uses the system D3D9 runtime directly.
A nonzero result means at least one combination failed. This diagnostic stays
outside the default build, regression suite and client package.

On the tested RTX 4080, indexed draws with one color surface worked at 1x,
2x and 4x. Two through four targets worked at 1x only. Both ps_2_0 and
ps_3_0 failed the multisampled MRT readbacks, including matched RGBA8
surfaces. The proposed scene layout (X8R8G8B8, R32F, two A8R8G8B8 targets
and D24S8 depth) returned black inside the triangle at 2x and 4x.
The mod retains its current GTAO path.

### Multisampled shadow receivers

On 2026-12-15 the owner requested "Retire the depth bypass and investigate multisampled receiver coverage and normal capture."
The shadow composite always uses the native depth comparison again.

Run `build/Release/mrt_probe.exe --receivers` after building the optional probe.
It replays two indexed triangles against D24S8 depth with EQUAL, then reads back
a single target containing coverage, octahedral normal and clamped light cosine.
A nonzero exit indicates at least one format failed linear capture or replay.

On the RTX 4080 at both 2x and 4x, a half-covered pixel resolved to 188/255
in RGBA8 red and 127/255 in alpha. FP16 preserved half coverage. Decoding the
averaged FP16 normal gave a light cosine of 0.71 versus 0.50 when averaged
after lighting. Even applying that average cosine to resolved brightness gave
134/255 versus 115/255 for individually shaded faces. Depth-equal blending
before resolve matched within one code value in both formats. This synthetic
test uses a constant shadow and distinct depths. It does not exercise PCSS,
coplanar draws or game performance. The camera depth capture remains single-sampled.

On 2026-12-15 the owner reported "Much better." and approved keeping native
depth-equal replay and stencil protection with "Let's do it".

With MSAA the renderer filters a single shadow mask
per pixel, then replays supported receivers against native depth with writes
disabled. Each face applies its own normal and emission weight to the samples
it owns. Isolated shadows still show the center sample. The fullscreen path
remains available if mask allocation or shader creation fails. Separate depths
in a pixel still share one shadow lookup.

The first depth-equal receiver marks bit zero per sample on the mod's D24S8
surface. Subsequent matches fail stencil. The initial scene clear provides
zero stencil and a stencil-only clear restores it after replay. Any intervening
stencil clear, stencil-enabled draw or failed stencil state query disables
the guard for that scene. Unguarded replay can darken coincident draws twice.

With the same RTX 4080 4K 4x MSAA legacy all-caster PCSS fixture, five alternating
runs gave median times of 0.852 ms without and 0.912 ms with the guard.
Dense medians were 3.911 and 3.776 ms respectively, with overlapping ranges.

On the RTX 4080, three alternating runs of the 4K 4x MSAA legacy all-caster PCSS
fixture gave median times of 1.17 ms (fullscreen) and 1.23 ms (replay).
Replacing the final fixture argument `--bench` with `--dense` adds 1024 indexed
receiver draws and yielded 4.49 and 5.07 ms respectively. These are synthetic
frame costs including the original draws.

### Experimental color bleed

On 2026-12-15 the owner approved trying horizon-based color bleed with
“Commit our stuff so far and then let's do this”.

On 2026-12-15 the owner requested "more halfway between the regular GTAO and the color bleed".
With GTAO enabled, set `ColorBleed=50` under `[GTAO]` and restart for that midpoint.
This halves the added bounce while keeping the original occlusion strength and radius.
The integer is a strength percentage from 0 to 100. Zero disables the effect.
With nonzero strength, Ctrl+B toggles the bounce while retaining GTAO.
Ctrl+I toggles a full-strength view of incoming color before surface tint.
Set GTAO=3 in Debug.ini to start in that view.

Each side of each GTAO slice samples the shaded scene at its winning horizon.
The blocked arc weights the contribution. The bloom brightness curve suppresses
bright donors. The existing depth-aware filter smooths RGB alongside visibility.
A depth-tested pass adds the bounce modulated by the shaded surface color.
This estimates one bounce from visible pixels. Offscreen surfaces contribute
nothing, and reflections or blended effects can contaminate the sampled color.

This adds up to eight color reads per pixel, a scene resolve and a composite
pass. It reuses the geometry replay. The extra 32-bit scene texture costs
31.6 MiB at 3840×2160 and stays allocated after toggling until target reset.
Normal rendering falls back to scalar GTAO if the bounce shaders or scene
resolve are unavailable.

### Inspect GTAO

On 2026-12-14 the project owner asked, “We need a GTAO debug view so that we can isolate it and see it by itself”.

With GTAO enabled, set GTAO=1 in Debug.ini for isolated visibility or
GTAO=2 for the Fresnel-only view. Restart to apply the selection.
In the isolated GTAO view, white is unoccluded
and darker gray indicates stronger occlusion. This shows filtered visibility
before material masking, lighting strength and bloom. UI drawn later stays
visible. Unsupported scenes can remain in color.

- Ctrl+F8 cycles through the configured weighted darkening factor (brighter means
  more darkening), receiver weight (green), reconstructed Fresnel color, and normal rendering. These
  diagnostics show the replay before the final native depth test.
- Ctrl+F10 switches between isolated visibility and normal GTAO.
- Ctrl+F11 switches between bypass and normal GTAO. Use this comparison for
  performance because isolation skips bloom and the final composite.
- Ctrl+F9 requires bloom. The two views are mutually exclusive.

## Directional shadows

Set these keys in `Graphics.ini` and restart the client.

```ini
[Shadows]
Enabled=1
Filter=PCSS
Distance=160
FrontendDistance=40
```

- Enabled=0 keeps stock shadows. Enabled=1 uses the [caster switches](#caster-categories).
- `PCF` uses 16 comparisons with a fixed footprint. `PCSS` searches for blockers
  and widens the filter with separation using a 16 degree light disk. It uses
  up to 48 extra filter taps and caps the radius at 40 shadow texels.

A missing or unknown filter selects PCSS.

On 2026-12-15 the owner said "Start with 40 for the front end and keep gameplay at 160. I like having both configurable in the ini."

Distance sets the width of the stabilized 4096 x 4096 shadow map in world
units. FrontendDistance applies during login, character selection and
character creation with the updated LUGraphics. The renderer uses Distance
when the provider is missing or the scene is unknown. Both keys take positive
whole numbers and default independently to the values above. Restart after
editing. The map center sits a quarter of the width ahead of the camera.
At 40 units the map has four times as many texels per unit as at 160.
For a diagnostic launch, set LU_TRACE_SHADOW_DISTANCE=1 in the launching
process to append profile changes to Logs/LU-ShadowDistance.txt.

The renderer prefers the first available character or item light
vector and falls back to a scenery light. The shadow pass reuses LU's
animation and corrects the receiver plane for each depth comparison.
On 2026-12-15 the owner requested "Replace the experimental terminator correction with normal-weighted shadow compositing."
After comparing the results on 2026-12-15, the owner confirmed “Agreed” to keeping normal weighting permanently and retiring the comparison toggle.
Full shadow reduces scene RGB by up to 50% before bloom. PCF and PCSS scale that
reduction by the clamped cosine between the authored normal and the light direction.
Receivers without authored normals keep full strength. Characters can shadow
themselves. Both modes use the same lit receivers and share the camera depth
replay with GTAO when active.

Only submitted, supported opaque draws cast. The stock Flair and two Basic
texture-times-diffuse pairs also receive when depth writes are on, blending is
off and the alpha comparison is at least 127. Both depth replay and MSAA
compositing sample the original texture with the original vertex fade. These
cutouts never enter the light map. Animated props can cast,
some equipment is missed, and culled characters cannot cast from off screen.
On 2026-12-15 the owner asked "When there is no valid sun, but we have shadows enabled, let's keep the blob shadow off."
In normal gameplay, enabling directional shadows suppresses stock circles
independently of the projection result. Without a usable sun direction the
mod skips projection. It never reuses a previous frame’s sun.
Only eligible blended draws matching the top mip of `textures/minifig/dropshadow.dds`
on sampler zero qualify.

On 2026-12-15 the owner asked "Could we also increase the max pcss blur?"
The cap doubled from 20 to 40 texels, keeping the inner 10 texels of the blocker search unchanged.

On 2026-12-15 the owner requested "Let's fix the composite depth comparison first."
In the fallback MSAA composite, the final depth test uses the nearest depth estimated across the pixel
from the smaller one-sided gradient on each axis. Shadow lookup and filtering
start from the center depth. The isolated view bypasses this test.

On 2026-12-15 the owner approved normal-aware bias and MSAA edge work with
"Let's do it." On supported materials, the lookup moves along the interpolated
normal by up to 0.75 shadow texels at grazing angles. This uses the existing
coverage texture even with GTAO off. Materials without normals keep the geometric
slope correction.

On 2026-12-15 the owner requested "Let's attack the MSAA artifact now".
At steep creases the fallback composite caps the neighboring depth correction at one
shadow texel. Discarding larger differences left some native samples unshadowed
even though the crease crossed the pixel within that limit.

### Inspect shadows

In Debug.ini, set Shadows=1 for caster classification, Shadows=2 for
isolated visibility or Shadows=3 for receiver normals. Zero starts in color.

On 2026-12-15 the owner approved investigating the character shading with
"Go ahead. We can disable gtao for now." These diagnostics work with GTAO off.

- **Ctrl+F1** toggles receiver-plane depth extrapolation for the shadow taps.
  It starts on. Turn it back on after comparing because slopes can self-shadow without it.
- **Ctrl+F2** shows the authored normals stored in the receiver texture. Color gradients
  indicate interpolated directions, magenta means no stored normal and black means
  zero receive weight or missing coverage. This view displays the folded normal
  before orienting it toward the camera.
- **Ctrl+F4** switches between PCF and PCSS.
- **Ctrl+F5** toggles isolated shadow visibility. White is lit and black is fully shadowed.
- **Ctrl+F6** returns to color and switches between directional shadows and stock circles.
- **Ctrl+F7** toggles caster classification. Green and yellow are selected
  casters (yellow marks equipment and vehicle candidates). Blue marks other
  receiver candidates. Black covers excluded and uncaptured surfaces.
- **Ctrl+P** in that view inspects the pixel under the cursor. Aim inside the
  object. An extra depth-equal replay encodes draw IDs, resolves MSAA if
  necessary and reads one pixel. This can pause the frame. An edge shared
  between draws can give a mixed or incorrect result. The title bar shows
  the result until leaving the view. `Logs/LU-Inspect.txt` in the mod directory keeps
  a local history. Selection describes eligibility, not whether the draw is
  inside the current shadow map. A mesh match alone cannot establish a LOT.

**Ctrl+F12** records a short draw trace under mods/LUGraphics/Logs.
Start with the camera still, then smash one object within four seconds. Use a
separate take for an enemy. Each CSV samples up to 32 frames, roughly 125 ms
apart, with a limit of 4096 draws per snapshot. Capture adds CPU and disk work.
LU-shadows-<pid>-<tick>.csv records the replay mode, caster counts, usable
sun direction, shadow and replay HRESULTs and whether projection succeeded
(ready). 8000000a marks a pass that did not run, 00000001 a skipped projection
and 00000000 success. These diagnostics run only during capture.
The companion LU-targets-<pid>-<tick>.csv shares resource IDs with LU-draws.
Each event points to the next draw by frame and draw number. Clear records
the client surface before MSAA substitution. A draw snapshot shows the actual
target after a transition. Bind and depth record successful surface changes,
copyFrom and copyTo pair StretchRect endpoints, and end marks EndScene.
Match texture to texture0 or texture1 in later draws to follow a rendered
image into a composite. Zero means no identified resource. Formats and clear
flags are decimal D3D9 values. Each frame records up to 4096 target events.
Resource numbers are temporary identities within one capture and may be reused
after destruction. Positions are model origins for recognized transforms.
The scene column marks whether the replay window is open at draw submission.
Neither resource numbers nor positions establish gameplay ownership.
For automated fixture checks only, Capture=1 under [Logging] in Debug.ini starts a
trace on the first clear. Run tests/check_trace.ps1
from the mod root after the Release build with stock shaders configured.

Run `python tools/inspect_draws.py <client-res-directory> <trace.csv>` with
an unpacked client to summarize alpha states and generate a candidates CSV.
It joins direct NIF references from the FDB to indexed triangle lists and strips by
topology, vertex count and primitive count. Multiple LOTs can share a model and unrelated meshes can
have identical counts. KFM rigs, repacked geometry and runtime-generated
bricks may have no match. Check the raw CSV for those and for dynamic buffers.
The candidate list is for investigation only.

Controls last until restart. With shadows disabled, Ctrl+F6 only toggles stock
circle suppression. Set HideCircles=1 in Debug.ini to start with circles hidden.

On 2026-12-15 the owner requested "suppressing LU's existing circular character shadows when we have shadows turned on."
The shadow strength is 50%.

### Optional LOT provider

On 2026-12-15 the owner requested “Let's do it. See if we can get the LOT directly from the client.”
The LUGraphics companion uses the Lucurate SDK's render component startup
callback to read the owner's object ID and templateId (LOT), the render
component ID, and the node translation if one exists. No game pointers are
retained. The graphics proxy can still run without the provider.

For Wonderland 1.10.64 with Lucurate and TrampolinePatcher already installed,
build with MSVC Win32 using [Squareville's SDK](https://github.com/Squareville/lucurate-sdk/tree/ade4e51608494f3390e277b32fd2f28a27b56bba).
The import definitions match the Lucurate exports used by the companion.

Use the [build commands](#build-and-test) with LU_SDK set to the SDK checkout.

For live ownership, with the client closed, place LUGraphics.dll in
`Client/mods/LUGraphics/` and append `LUGraphics` after the other entries in
`Client/lucurateloadorder.luc`. Remove that line to disable it on next launch.
On 2026-12-15 the owner requested "disable diagnostic logging by default".
Set `LogObjects=1` under `[Logging]` in Debug.ini and restart to enable startup diagnostics.
The default of zero keeps both CSVs closed and preserves live ownership.
With logging enabled each launch writes `Client/mods/LUGraphics/Logs/LU-lots-<pid>-<tick>.csv`. Run
`python tools/LUGraphics/verify.py <lot-csv> [draw-csv ...]` with the CSVs
under the client directory. The verifier checks LOT and render ID pairs
against the client database. Optional Ctrl+F12 traces show candidate meshes
only. A component may start before its node exists or has moved from the
origin. Startup events do not establish which objects are still visible.

On 2026-12-15 the owner requested “See if we can follow the scene graph all the way down to the GPU buffers.”
With startup logging enabled, LUGraphics also writes `LU-graph-<pid>-<tick>.csv`.
The probe visits NiNode children and fingerprints the first 16 object-space
XYZ positions of each NiGeometry with CPU vertex data. It uses the SDK's
NiObject::GetStreamableRTTI entry and stops traversal on a layout fault.

During Ctrl+F12 capture only, the graphics proxy samples static indexed
draws with a known shader, zero-based ranges and float3 POSITION0 at the
start of stream zero. It renders the same positions as points into a float
target and reads them back in batches. This can stall the GPU during capture.
`LU-buffers-<pid>-<tick>.csv` associates each fingerprint with the vertex and
index buffer IDs from the corresponding draw CSV. The index buffer ID
records the binding only. No index contents are compared.

Run `python tools/LUGraphics/match.py <draw-csv> ...` with the original
filenames in one directory. The report matches vertex count and ordered
position fingerprint against graph records through each draw's time.
A unique candidate is evidence of matching geometry, not proof of ownership.
Shared assets, identical prefixes, destroyed objects and buffer reuse can
confuse the match. These results never change shadow selection.

The first four Wonderland captures on 2026-12-15 matched the launchpad
meshes to LOTs 14249 and 14303 and equipped geometry to 12809 and 7538.
The small pad matched despite its root offset. Two LOTs (7621 and 7622)
shared a fingerprint. The hair mesh matched the first 16 positions in
`cc_hair_08.nif` but had no corresponding probe entry. Keep the existing
shader and asset classification available for such cases.

#### Direct GPU buffer references

On 2026-12-15 the owner asked "Let's do it. See if we can get the GPU buffer references directly."

With the probe loaded, Ctrl+F12 also writes `LU-refs-<pid>-<tick>.csv`.
Keep the draws, buffers and refs CSVs together and run
`python tools/LUGraphics/refs.py <draw-csv>`. For Wonderland 1.10.64
Win32, the probe walks live base render component trees during capture.
On rigid geometry, `NiGeometryData::ext0` points to a descriptor holding
the index buffer and a stream-zero chip pointing to the vertex buffer.
The layout was informed by [NiGeometryBufferData](https://github.com/WallSoGB/yUI-NVSE/blob/HEAD/CommonLib/Gamebryo/NiGeometryBufferData.hpp)
and [NiVBChip](https://github.com/WallSoGB/yUI-NVSE/blob/HEAD/CommonLib/Gamebryo/NiVBChip.hpp).

The trace converts both references to capture-local IDs using the D3D9
bindings from GetStreamSource and GetIndices. The report joins on frame,
both IDs, vertex count and stride. It checks the position fingerprint
independently. Raw addresses stay in memory.

Five in-world captures on 2026-12-15 matched 21,790 of 26,298 known-category
indexed draws across 147 sampled frames. All matches agreed with the
position check, including all 38 recognized launchpad draws and 646
recognized smashable draws. For 219 draws, several LOTs shared the pair.
Each group agreed on its asset category (hammer parts, hoods or chassis).
The 4,508 misses included skinned draws and hair. Only captures request the position hash and readback for verification.

### Caster categories

On 2026-12-15 the owner said "we can ditch the characters-only mode idea, I like your new config syntax with categories".
On 2026-12-15 the owner requested “split off the shadow caster table into its own ini”.
Keep `ShadowCasters.ini` beside `Graphics.ini`. When upgrading, move
[ShadowCasters], [MiscLOT], [MiscMesh], [IncludeLOT], [ExcludeLOT], [IncludeAsset]
and [ExcludeAsset] together to that file. Keep [Shadows] in Graphics.ini.
The four switches under `[ShadowCasters]` control these groups.

- `Characters` covers players, NPCs, enemies, pets, summons, equipped items and hair.
- `Smashables` covers intact smashables and loose bricks.
- `Vehicles` covers cars, rockets and mounts.
- `Misc` covers all launchpads, player mailboxes, binoculars and Nexus Force plaques.

Set `Enabled=1` under `[Shadows]` and restart. All groups default on.
Use `0` to disable a group. Example settings follow.

```ini
[ShadowCasters]
Characters=1
Smashables=1
Vehicles=1
Misc=1

[MiscLOT]
; 3964=1
[MiscMesh]
; 6743/S01__VendorRack=1
; 6678/S30__TreePlatform=1
[IncludeLOT]
[ExcludeLOT]
[IncludeAsset]
[ExcludeAsset]
```

Run `python tools/build_casters.py <unpacked-client-res-directory>` from the
mod root to generate the fallback table and local `build/Objects.tsv`.
The package step stages it as mods/LUGraphics/Data/Objects.tsv. Its fields are LOT, category, object
name and render asset. It is loaded once at startup. Live overrides require
this catalog and the updated LUGraphics. Each section takes one key per line
with `=1`. Use a numeric LOT or a full render path from the TSV.
Precedence is ExcludeLOT, IncludeLOT, MiscLOT, ExcludeAsset, IncludeAsset,
then MiscMesh and finally the catalog group. MiscLOT adds a LOT to the switchable Misc group.

On 2026-12-15 the owner said "You still select casters by ID, but then you also can select a specific subobject within the hierarchy of the object."

For a glom, leave the whole LOT out of [MiscLOT]. Under [MiscMesh], use
LOT/node=1 with an exact, case-insensitive node name. This adds every
matching branch in that LOT to Misc, including all descendants. For example,
6743/S01__VendorRack selects the pirate area's three LODs. On Mountain 1,
6678/S30__TreePlatform and 6678/S30__TreePlatform1 select separate siblings.
A single merged mesh is the smallest selectable unit.

Ctrl+P in the classification view shows the named chain from the picked mesh
toward the root and suggests a key for the nearest named LOD group or the
closest named node. Use another ancestor from that chain to select a larger
branch. The key is a suggestion only. Edit the INI and restart to apply it.
If a selected branch shares a buffer pair with a conflicting owner, the draw
is excluded from casting.

The provider walks live base render components on each selective shadow or
classification replay. The renderer joins both buffer identities, vertex
count and stride within that replay. Shared owners must agree on the group.
Missing and conflicting ownership or traversal failures use the shader,
mesh and motion rules below. No runtime mesh readback is needed for this
join. Traversal cost depends on the loaded scene.

Misc includes component 67, LU Mailbox (3964), the world binoculars and
the Story Plaque and Nexus Tower plaque (8139 and 13054). The separate
smashable NS mailbox remains in Smashables. Vehicle modules use component
28 and possessables use 108. Pet component 26 belongs to Characters.

### Shader and mesh fallback

On 2026-12-15 the owner confirmed "Sounds good. I agree with your proposed characters behavior. Go ahead".

The agreed target is for players, NPCs, enemies, pets, equipped items, smashables
and loose pieces from smashed enemies and smashables to cast and receive.
On 2026-12-15 the owner reported “Nosecone of the rocket seems to not be casting shadows”
and asked “The launchpads also don't cast shadows, can we get them casting shadows?”

The fallback recognizes equipped rocket modules (component 28, ModuleComponent
buildType 3) and rocket launchpads (component 67). These roles take priority
over scenery aliases of the same asset. For example, the classic nose cone
also appears as three crate graphics. Those instances can cast too.
Distinct assets with conflicting roles remain excluded, including a 70-vertex,
40-triangle pad mesh shared by count with two Ninjago monastery models.
Ctrl+F7 shows the rocket modules in yellow and the launchpads in green.

Other scenery, terrain and alpha cutouts receive only. Transparent effects do neither.
Run `python tools/build_casters.py <unpacked-client-res-directory>` from the
mod root to regenerate src/smashables.inc before a build. The installed DLL
needs no database lookup. The table groups rigid meshes by topology, vertex
count and primitive count. Variants can share a signature when they agree on
the role. Equipment uses ItemComponent.equipLocation. Smashables use the
Smashables category or isSmashable flag, excluding ordinary Environmental
registrations. For a textured smashable sharing counts with untextured
scenery, require a bound texture at the color sampler recorded for the
active shader, including both near and distant Sentinel crate materials.
This checks material use, not texture identity. Only supported opaque rigid
surfaces with authored normals qualify. Equipment on display can match too.
The index cannot resolve every shared LOT, unindexed model or runtime LOD.

For the captured rigid brick shader, compare sets of world transforms for
each mesh size across consecutive replays. When a pose disappears and another
appears, the new pose casts. Resting pieces keep casting while continuously
visible. This costs one observation before motion can be detected. Visibility
changes and unrelated moving bricks can look like debris. No parent object
ID is available. Live ownership takes precedence over these estimates.

On 2026-12-15, five runs each of the 4K 4x MSAA Characters PCF fixture
gave a median of 1.381 ms/frame for opaque view 4 and 1.590 ms/frame
for Flair view 16. The latter includes texture and geometry setup. These are
whole fixture times. In-game cost depends on foliage coverage and overdraw.

## Build and test

From this directory in PowerShell, with Visual Studio 2022 C++ and a Windows SDK,
run each command after the previous one succeeds. Tests require a D3D9 device
supporting 2x and 4x. Close the client before copying a release.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DLU_SDK="C:/path/to/lucurate-sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cpack --config build/CPackConfig.cmake -C Release -B build
```

On 2026-12-16 the owner approved organizing tests by feature with “Go ahead”.
The fixture shares device setup across feature files in `tests/`. Use
`ctest --test-dir build -C Release --print-labels` to list available groups.
Run one group with `ctest --test-dir build -C Release -L ssr --output-on-failure`.
The original test names still work with `-R`.

For positive bloom coverage, pass `-DLU_WORLD_FXO="C:/path/to/res/shaders/precompile/legopplighting.fxo"`
to the configure command before building. The optional tests read the verified stock
effect locally. They check emitted color, occlusion, zero emission, unchanged UI
and target rebinds at each sample setting with bloom off and on. With the
stock basicshaders.fxo alongside the world effect they also check dim, bright
and intermediate unlit red surfaces in debug and normal rendering.

For optional synthetic 4K timings, append `--bench`, `--dense` or `--plastic` to a
configured emission fixture command from `ctest --test-dir build -C Release -N -V`.
The dense variant adds 1024 small indexed draws. The plastic variant also varies pigment and binds a cubemap. Compare the 4, ao4 and
mask4 cases on the same machine. These times include presentation and one
readback per 20 timed frames. The final RGB checksum is computed outside the timed region.

The fixture runs in isolated configuration directories. It checks edge coverage,
depth occlusion, render state, target changes and recovery after a rejected reset.
CPack checks the staged file list and creates build/LU-Graphics-dev-win32.zip.
It includes the companion, runtime settings, data and third-party notices.
Generate build/Objects.tsv first to include the optional ownership catalog.
For a renderer-only build, leave LU_SDK empty and skip CPack.

## Scope

On 2026-12-14 the project owner asked, “Would we keep the configuration file so that we can disable MSAA?”
and “Would we want this dll to also handle future rendering mods?” The decision was
“Let's do that.” The proxy owns configuration and device lifetime. MSAA substitutes paired targets for a full primary scene clear and
resolves before UI rendering. The implementation and fixture derive from
`lu-renderer/apps/original_client_d3d9_trace` and build independently.

On 2026-12-14 the project owner said, “Yes let's do bloom next.” Bloom is
independent of MSAA.

On 2026-12-14 the project owner requested bloom that is “high quality, soft,
and relatively subtle” and said “I would stick with conventional bloom techniques.”
The production preset has no strength control.

On 2026-12-14 the project owner requested, “Let's add a bloom debug that we can flip on”.
The optional source view leaves the production weights unchanged.

On 2026-12-14 the project owner requested, “Investigate the unlit shaders and extend the debug view first.”

On 2026-12-14 the project owner approved the in-game preset, “Agreed. Let's make this the production preset, enable bloom by default alongside 4x MSAA, and commit both repos.”
The base bloom weights from full to eighth resolution are 0.032, 0.070, 0.190 and 0.408.

On 2026-12-14 the project owner requested “Let's increase bloom intensity by 20% across the board”.
The first adjustment brought the combined halo to 1.20 times the base weights.
On 2026-12-14 the project owner requested “Let's increase bloom intensity another 25%”.
All sources now use a combined multiplier of 1.50 before highlight compression.

On 2026-12-14 the project owner said “Start unlit bloom at 50% strength and keep the debug view available.” They also requested “Let's bump up bloom on superemissive by 50%”. The source multiplier increased from 10 to 15 before blur and highlight compression.

On 2026-12-14 the project owner revised the unlit preset, “Bright unlit materials should glow at 100% instead of 50%”. The brightness gate and SuperEmissive multiplier remain unchanged.

## Distribution

On 2026-12-14 the project owner clarified, “LU-rebuilt is the rebuilt client. This is a client mod. They are different.”
Squareville/LU-Graphics-Mod owns the source, tests and default configuration for
the original client. On 2026-12-16 the owner approved the manual package,
“Alright let's do it, but without the installer”. The client creates its D3D9
device before Lucurate starts. Keep d3d9.dll beside the executable and place
the optional Lucurate companion, settings, data and logs in mods/LUGraphics.
Distribute the mod alone. On 2026-12-16 the owner requested “I want to preserve those” for the
Wonderland settings. The package starts in normal color with shadow controls
active and diagnostic logging off.

On 2026-12-16 the owner asked “can we dramatically simplify our graphics mod readme and install text files?”
The [README](README.md) covers everyday use. This reference keeps the build instructions and rendering notes.
