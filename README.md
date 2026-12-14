# LU Graphics

Keep `d3d9.dll` and `LU-Graphics.ini` beside `legouniverse.exe`. The client loads the
32-bit Direct3D 9 proxy automatically. Leave Lucurate and its load order unchanged.

Set `Samples` under `[MSAA]` to 0 (native), 2 or 4 and restart. Missing MSAA settings
default to 4. Unrecognized values disable MSAA. If the adapter cannot support the
requested color and depth samples, rendering stays native. Remove the local proxy
to uninstall. Installing another d3d9.dll in the same folder would replace it.

## Authored bloom

Bloom defaults to on, including when the INI or its bloom section is missing.
Set `Enabled=0` under `[Bloom]` and restart to disable it independently of MSAA.
The mod accepts only the 16 reviewed shader pairs from the stock 1.10.64
high-quality world effect. Ordinary bright surfaces and UI do not generate glow.
Opaque, stable indexed geometry can contribute brick, vertex, texture and tinted
texture colors. Blended, cutout, fading and streaming draws are skipped.

The renderer replays eligible draws against scene depth, resolves the FP16
emission buffer and applies a separable Gaussian blur at full, half, quarter
and eighth resolution. It combines the four scales before UI, depth clears,
target changes or scene end while the original depth buffer is still available. It supports native, 2x and 4x samples. An interrupted scene,
unsupported target or overflow of the preview's 256-draw budget skips bloom.
The renderer allocates bloom targets on demand and releases them after 120 idle
frames or a device reset. The SDK compiles the shaders into the DLL at build time.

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
and target rebinds at each sample setting with bloom off and on.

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
The only bloom setting is `Enabled`.

On 2026-12-14 the project owner approved the in-game preset, “Agreed. Let's make this the production preset, enable bloom by default alongside 4x MSAA, and commit both repos.”
The approved bloom weights from full to eighth resolution are 0.032, 0.070, 0.190 and 0.408.

## Distribution

On 2026-12-14 the project owner clarified, “LU-rebuilt is the rebuilt client. This is a client mod. They are different.”
Squareville/LU-Graphics-Mod owns the source, tests and default configuration for
the original client. Wonderland distributes only d3d9.dll and LU-Graphics.ini.
