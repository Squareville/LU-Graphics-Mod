# LU Graphics

Keep `d3d9.dll` and `LU-Graphics.ini` beside `legouniverse.exe`. The client loads the
32-bit Direct3D 9 proxy automatically. Leave Lucurate and its load order unchanged.

Set `Samples` under `[MSAA]` to 0 (native), 2 or 4 and restart. Missing settings
default to 4. Unrecognized values disable MSAA. If the adapter cannot support the
requested color and depth samples, rendering stays native. Remove the local proxy
to uninstall. Installing another d3d9.dll in the same folder would replace it.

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

The fixture runs in isolated configuration directories. It checks edge coverage,
depth occlusion, render state, target changes and recovery after a rejected reset.
Copy only the two files in `build/package` to the Wonderland client repository. Preserve local INI edits on updates.

## Scope

On 2026-12-14 the project owner asked, “Would we keep the configuration file so that we can disable MSAA?”
and “Would we want this dll to also handle future rendering mods?” The decision was
“Let's do that.” The proxy owns configuration and device lifetime. MSAA is the
only feature. It substitutes paired targets for a full primary scene clear and
resolves before UI rendering. The implementation and fixture derive from
`lu-renderer/apps/original_client_d3d9_trace` and build independently.

## Distribution

On 2026-12-14 the project owner clarified, “LU-rebuilt is the rebuilt client. This is a client mod. They are different.”
Squareville/LU-Graphics-Mod owns the source, tests and default configuration for
the original client. Wonderland distributes only d3d9.dll and LU-Graphics.ini.
