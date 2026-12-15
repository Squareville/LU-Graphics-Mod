# LU Graphics

Keep `d3d9.dll` and `LU-Graphics.ini` beside `legouniverse.exe`. The client loads the
32-bit Direct3D 9 proxy automatically. Leave Lucurate and its load order unchanged.

Set `Samples` under `[MSAA]` to 0 (native), 2 or 4 and restart. Missing MSAA settings
default to 4. Unrecognized values disable MSAA. If the adapter cannot support the
requested color and depth samples, rendering stays native. Remove the local proxy
to uninstall. Installing another d3d9.dll in the same folder would replace it.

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

With bloom enabled, add `Debug=1` under `[Bloom]` and restart. The game starts
in the source view. Press **Ctrl+F9** with the game focused to toggle between
the source view and normal bloom. Remove the key or set it to 0 and restart
to disable the shortcut. Debugging defaults to off.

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

## Ground-truth ambient occlusion (GTAO)

On 2026-12-14 the project owner said “GTAO should be disabled by default,
before we commit our gtao implementation.” Only an explicit `Enabled=1` under
`[GTAO]` opts in. Restart after editing. Missing or invalid settings leave it
off. GTAO runs before bloom, independently of MSAA and bloom. The bloom
diagnostic view bypasses GTAO.

On 2026-12-14 the project owner approved the single-replay design with
“Let's do it”. GTAO replays eligible geometry once into a full-resolution
INTZ depth buffer and a texture holding surface normals and receive weights.
The horizon pass uses a 0.65 view-unit radius and four angular slices with
five samples per side. A depth-aware 5x5 filter smooths the result.

The base composite multiplies shaded RGB by `1 - 0.5 * weight * (1 - visibility)`
before bloom. This affects direct light, rim and reflections together.
Hardware depth testing protects nearer opaque geometry. Multiplicative
blending preserves individual MSAA samples. The replay is single-sampled,
so it can miss subpixel details. Translucent effects already blended into
the scene without depth writes can also darken.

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
The distributed configuration sets both GTAO flags to zero.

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

On 2026-12-15 the project owner approved Fresnel occlusion with
“Looks great. Let's commit this, with debug off and gtao off by default also.”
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

With the same RTX 4080 4K 4x MSAA Everything PCSS fixture, five alternating
runs gave median times of 0.852 ms without and 0.912 ms with the guard.
Dense medians were 3.911 and 3.776 ms respectively, with overlapping ranges.

On the RTX 4080, three alternating runs of the 4K 4x MSAA Everything PCSS
fixture gave median times of 1.17 ms (fullscreen) and 1.23 ms (replay).
Replacing the final fixture argument `--bench` with `--dense` adds 1024 indexed
receiver draws and yielded 4.49 and 5.07 ms respectively. These are synthetic
frame costs including the original draws.

### Inspect GTAO

On 2026-12-14 the project owner asked, “We need a GTAO debug view so that we can isolate it and see it by itself”.

Set both `Enabled=1` and `Debug=1` in `[GTAO]` and restart. Debug is off
when omitted. Use `Debug=2` to start in the Fresnel-only view instead.
In the isolated GTAO view, white is unoccluded
and darker gray indicates stronger occlusion. This shows filtered visibility
before material masking, lighting strength and bloom. UI drawn later stays
visible. Unsupported scenes can remain in color.

- Ctrl+F8 cycles through the 50% weighted darkening factor (brighter means
  more darkening), receiver weight (green), reconstructed Fresnel color, and normal rendering. These
  diagnostics show the replay before the final native depth test.
- Ctrl+F10 switches between isolated visibility and normal GTAO.
- Ctrl+F11 switches between bypass and normal GTAO. Use this comparison for
  performance because isolation skips bloom and the final composite.
- Ctrl+F9 still requires Bloom Debug. The two views are mutually exclusive.

## Directional shadows

Set these keys in `LU-Graphics.ini` and restart the client.

```ini
[Shadows]
Mode=Off
Filter=PCSS
Debug=0
```

- `Off` keeps LU's stock shadows. This is the default.
- `Characters` casts from skinned draws, rigid item candidates, recognized
  smashable meshes and moving loose bricks.
- `Everything` also casts from supported opaque scenery.
- `PCF` uses 16 comparisons with a fixed footprint. `PCSS` searches for blockers
  and widens the filter with separation using a 16 degree light disk. It uses
  up to 48 extra filter taps and caps the radius at 40 shadow texels.

Mode takes precedence over the old Enabled switch. Without Mode, Enabled=1
selects Characters. An unknown mode disables replacement shadows. A missing or unknown
filter selects PCSS.

One stabilized 4096 x 4096 map covers 160 world units centered 40 units ahead
of the camera. Both modes prefer the first available character or item light
vector. Everything can fall back to a scenery light. The shadow pass reuses LU's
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
cutouts never enter the light map, including in Everything. Animated props can cast,
some equipment is missed, and culled characters cannot cast from off screen.
A successful shadow pass enables stock circle suppression for the next frame.
Only eligible blended draws matching the top mip of `textures/minifig/dropshadow.dds`
on sampler zero qualify. Scene changes can leave a frame of overlap or missing circles.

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

With shadows enabled, use Debug=2 to start in color with controls active,
Debug=1 for caster classification, Debug=3 for isolated shadows or Debug=4 for
the receiver normal preview. Zero disables controls.

On 2026-12-15 the owner approved investigating the character shading with
"Go ahead. We can disable gtao for now." These diagnostics work with GTAO off.

- **Ctrl+F1** toggles receiver-plane depth extrapolation for the shadow taps.
  It starts on. Turn it back on after comparing because slopes can self-shadow without it.
- **Ctrl+F2** shows the authored normals stored in the receiver texture. Color gradients
  indicate interpolated directions, magenta means no stored normal and black means
  zero receive weight or missing coverage. This view displays the folded normal
  before orienting it toward the camera.
- **Ctrl+F3** switches between Characters and Everything.
- **Ctrl+F4** switches between PCF and PCSS.
- **Ctrl+F5** toggles isolated shadow visibility. White is lit and black is fully shadowed.
- **Ctrl+F6** returns to color and switches between directional shadows and stock circles.
- **Ctrl+F7** toggles material classification. Green marks skinned draws, recognized smashables and moving pieces. Yellow marks
  item candidates, blue marks other receiver candidates and black marks excluded or
  uncaptured surfaces. The colors describe materials in both casting modes.

**Ctrl+F12** with shadow debug enabled records a short draw trace beside the DLL.
Start with the camera still, then smash one object within four seconds. Use a
separate take for an enemy. Each CSV samples up to 32 frames, roughly 125 ms
apart, with a limit of 4096 draws per snapshot. Capture adds CPU and disk work.
Resource numbers are temporary identities within one file and may be reused
after destruction. Positions are model origins for recognized transforms.
The scene column marks whether the replay window is open at draw submission.
Neither resource numbers nor positions establish gameplay ownership.
For automated fixture checks only, Capture=1 in the Shadows section starts a
trace on the first clear with shadow debug enabled. Run tests/check_trace.ps1
from the mod root after the Release build with stock shaders configured.

Run `python tools/inspect_draws.py <client-res-directory> <trace.csv>` with
an unpacked client to summarize alpha states and generate a candidates CSV.
It joins direct NIF references from the FDB to indexed triangle lists and strips by
topology, vertex count and primitive count. Multiple LOTs can share a model and unrelated meshes can
have identical counts. KFM rigs, repacked geometry and runtime-generated
bricks may have no match. Check the raw CSV for those and for dynamic buffers.
The candidate list is for investigation only.

Controls last until restart. With shadows disabled, Ctrl+F6 only toggles stock
circle suppression in debug mode and Debug=2 starts with circles hidden.

On 2026-12-15 the owner requested "suppressing LU's existing circular character shadows when we have shadows turned on."
The owner then specified "For shadow settings, I want shadows off, characters only, and everything. I also want filtering settings PCF and PCSS."
and "Raise full shadow strength to 50%".

On 2026-12-15 the owner requested "shadows off, but with filtering set to PCSS"
and asked about shadow draw distance, "Can we double it?" The map width, depth,
forward offset and resolution doubled together to preserve world-space detail.

### Characters mode design

On 2026-12-15 the owner confirmed "Sounds good. I agree with your proposed characters behavior. Go ahead".

The agreed target is for players, NPCs, enemies, pets, equipped items, smashables
and loose pieces from smashed enemies and smashables to cast and receive.
Scenery, terrain and alpha cutouts receive only. Transparent effects do neither.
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
ID is available. Shader classification still takes precedence for skinned and item draws.

On 2026-12-15, five runs each of the 4K 4x MSAA Characters PCF fixture
gave a median of 1.381 ms/frame for opaque view 4 and 1.590 ms/frame
for Flair view 16. The latter includes texture and geometry setup. These are
whole fixture times. In-game cost depends on foliage coverage and overdraw.

## Build and test

From this directory in PowerShell, with Visual Studio 2022 C++ and a Windows SDK,
run each command after the previous one succeeds. Tests require a D3D9 device
supporting 2x and 4x. Close the client before copying a release.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix build/package
```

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
Copy only the two files in `build/package` to the Wonderland client repository. Preserve local INI edits on updates.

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
the original client. Wonderland distributes only d3d9.dll and LU-Graphics.ini.
