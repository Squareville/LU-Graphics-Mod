# Build and test

[Documentation](README.md)

Build for client 1.10.64 with MSVC Win32 using [Squareville's SDK](https://github.com/Squareville/lucurate-sdk/tree/ade4e51608494f3390e277b32fd2f28a27b56bba).
The import definitions match the Lucurate exports used by the companion.

From the repository root in PowerShell, with Visual Studio 2022 C++ and a Windows SDK,
run each command after the previous one succeeds. Tests require a D3D9 device
supporting 2x and 4x. Close the client before copying a release.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 -DLU_SDK="C:/path/to/lucurate-sdk"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The fixture shares device setup across feature files in `tests/`. Use
`ctest --test-dir build -C Release --print-labels` to list available groups.
Run one group with `ctest --test-dir build -C Release -L ssr --output-on-failure`.
The original test names still work with `-R`.

For client integration tests, pass `-DLU_WORLD_FXO="C:/path/to/res/shaders/precompile/legopplighting.fxo"`
to the configure command before building. CMake registers additional lighting and shadow tests
when it finds matching client assets. Check the available groups before comparing test counts.
The bloom tests check emitted color, occlusion, zero emission, unchanged UI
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

## Package the mod

A full ZIP requires the Lucurate SDK and both data catalogs. From the repository root,
use Python 3 to generate `build/objects.tsv` from the unpacked client. The same command
refreshes the [caster signatures](../src/generated/caster_signatures.inc) compiled into the renderer,
so rebuild before packaging. [Emitter data](lights.md#emitter-catalog) is already checked in.

```powershell
python tools/build_casters.py "C:/path/to/client/res"
cmake --build build --config Release
cpack --config build/CPackConfig.cmake -C Release -B build
```

CPack checks the file list and rejects empty catalogs before writing `build/LU-Graphics-dev-win32.zip`.
For a renderer-only build, leave `LU_SDK` empty and skip packaging.

## Alpha 5 player package

> "Yes enable PBR by default (still off in wonderland client repo)" - Hollis, 2026-12-20

Keep the Wonderland repository's explicit opt-out separate from the public INI.
Use a player build with `LU_PROBE_BAKER=OFF`. After testing and running CPack,
point `$pack` at the reviewed bake folder or the extracted Alpha 5
`mods/lugraphics/probes` directory. It must contain manifest.json and the DDS files.

```powershell
python tools/ProbeBaker/player.py build/LU-Graphics-dev-win32.zip $pack build/LU-Graphics-v0.1.0-alpha.5-win32.zip --omit 1204 --omit 1900 --omit 1900.Scene16 --omit 1900.Scene56
```

The [four held captures](../tools/ProbeBaker/VALIDATION.md) stay out of the player ZIP.
Verify the 134-entry packaged manifest against SHA-256
`52db59cbbbf5329ed670d38ca67a380e0ae32aa0a7cb06c69ccb99bae541adae`.
Publish only the player ZIP and its checksum. Keep the baker and server private.

## MSAA probes

### Multisampled MRT compatibility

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

## Distribution

Distribute the mod alone. The client creates its D3D9 device before Lucurate starts. Keep d3d9.dll beside the executable and place
the Lucurate companion, settings, data and logs in mods/lugraphics.

The package starts in normal color with shadow controls
active and diagnostic logging off.

See [install.txt](../install.txt) for installation.
