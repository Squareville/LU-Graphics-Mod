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

The 1.10.64 catalog contains 447 shader pairs. 383 can receive occlusion.
The others, including the reviewed unlit lights, supply depth only.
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
