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
The approved bloom weights from full to eighth resolution are 0.032, 0.070, 0.190 and 0.408.

On 2026-12-14 the project owner said “Start unlit bloom at 50% strength and keep the debug view available.” They also requested “Let's bump up bloom on superemissive by 50%”. The source multiplier increased from 10 to 15 before blur and highlight compression.

On 2026-12-14 the project owner revised the unlit preset, “Bright unlit materials should glow at 100% instead of 50%”. The brightness gate and SuperEmissive multiplier remain unchanged.

## Distribution

On 2026-12-14 the project owner clarified, “LU-rebuilt is the rebuilt client. This is a client mod. They are different.”
Squareville/LU-Graphics-Mod owns the source, tests and default configuration for
the original client. Wonderland distributes only d3d9.dll and LU-Graphics.ini.
