# LU Probe Baker

On 2026-12-19 Hollis asked for unattended travel. “Our offline probe capture should be fully automated. I don't want to have to run around to every world.”

Read [the author guide](AUTHOR.md) for the portable GUI and CLI. [Delivery scope](DELIVERY.md) records the approved boundary. The player renderer loads DDS files. Only a separate author build drives the game camera.

## Building local candidates

Build the normal Win32 renderer and companion with the Lucurate SDK and the usual CPack checks. Build the separate camera driver and tools from the graphics repository root.

~~~powershell
cmake -S . -B build/author -A Win32 -DLU_PROBE_BAKER=ON
cmake --build build/author --config Release --target d3d9
python -B tools/ProbeBaker/build.py
python -B -m unittest discover -s tools/ProbeBaker
~~~

Package with 64-bit CPython 3.14 including Tcl/Tk and the Visual C++ redistributable files installed with the build tools. Pass the matching Wonderland server checkout, the lab staging directory and both trusted client roots. The packager records executable fingerprints and copies a fixed list of supporting binaries. It leaves the game executable, resources and databases behind.

~~~powershell
python -B tools/ProbeBaker/package.py --server $ServerCheckout --stage $Lab --client $Vanilla --client $Wonderland --candidate build/Author
python -B tools/ProbeBaker/player.py build/LU-Graphics-dev-win32.zip $Bakes build/Player.zip
~~~

The lab contains Server with the matching loopback master and auth binaries, migrations and supporting DLLs, plus Client with the loader builds, companion and catalogs. WorldServer comes from build/ProbeBaker. No new package may use a development client as a release tree. The player command takes the checked CPack output and verifies the reviewed bake folder against the repository INI. An intentionally excluded section needs an explicit --omit argument. A release candidate is local only. See [distribution notes](DISTRIBUTION.md).

## Capture

The author renderer verifies the native gameplay projection on each of six views and restores the previous camera after rendering. It skips recognized character draws and additive effects without depth writes, excluding the native sky from that filter. Capture occurs after scene lighting and before camera postprocessing. Unknown shaders and animated world objects can still appear. Inspect the faces before shipping.

The encoder generates eight levels of 128-square BC1 cubemaps with GGX prefiltering. A validated temporary file replaces each completed output. A separate journal records the lens, scene, format, source fingerprint and output digest. Resume rechecks every digest. Changed resource names select fresh staging. Changed sizes or write times invalidate the outputs. The player reads local overrides first and falls back to the baseline if an override is absent or invalid. Gameplay uses the native environment transition with SSR hit priority.

## Development travel smoke test

The older travel-only command is separate from the packaged app. It checks the local developer workspace without capturing cubemaps.

From the graphics mod checkout in PowerShell, run the default round trip.

```powershell
.\tools\ProbeBaker\Bake-Probes.ps1
```

The client opens automatically. Leave it alone while it travels from Red Blocks to Concert, over to Sentinel Camp, and back to Red Blocks. The tool closes its own processes when it finishes or encounters an error. Use one invocation at a time.

```powershell
.\tools\ProbeBaker\Bake-Probes.ps1 -Plan -All
.\tools\ProbeBaker\Bake-Probes.ps1 -World 1200
.\tools\ProbeBaker\Bake-Probes.ps1 -Probe '1200.Group7 1'
.\tools\ProbeBaker\Bake-Probes.ps1 -All
python -B tools/ProbeBaker/test_travel.py
```

`-Plan` lists character destinations without building or opening the game. Use `-Build` after updating C++ sources or the local server build. Missing binaries trigger a build automatically. The controller prints the run directory under `build/ProbeBaker/trip-*`. Check `login.txt` for startup and `travel.log` for actions, actual positions, resolved sections, native scene IDs and transition masks. A nonzero exit means the route is incomplete.

## Local inputs

- Windows x64, Python 3.14, Visual Studio 2022 C++ x86 and x64 toolchains, and the local Lucurate SDK under `build/lucurate-sdk`.
- The local Wonderland workspace defaults to `V:\LEGO Universe\Workspaces\Wonderland`. Set `WONDERLAND_HOME` to use another matching layout. The local client must include LU Graphics with environment logging and the loopback login configuration.
- Use the matching Wonderland x64 Release build in `Cache/Build`, including the original project files, object files, dependencies and the Local.cmake loopback overlay. The developer build reuses these objects and compiles its own WorldServer entry point. Rebuild the matching local cache first if the server checkout changes.
- The first run copies about 18 GB of client resources. Further runs reuse the copy. The disposable database, server files and application logs stay under the ignored build tree. Runs retain their records for debugging. Do not distribute that tree.

## Travel checks

The launcher starts a fresh SQLite database, makes a regular player with a local play key and a single test character, then signs in normally. It uses loopback ports 21001, 22000 and 22005 with world ports starting at 23000. A Windows job owns the processes. The baker has no dependency on the regular Wonderland account or PlayerData.

Only the ready test character in the addressed world instance consumes a sequenced request. World transfers use SendToZone. The destination must report ready before a teleport can be sent. The controller uses client-reported movement and requires an acknowledgement for the current sequence. Character positions use the authored lens as the teleport start, allowing five units of horizontal and vertical landing tolerance. Concert and Red Blocks use different staging positions for their shared lens. After arrival, motion outside the landing tolerance restarts the lighting check.

The client writes LU Graphics environment events. An authored scene override takes precedence over its group. After arrival, the matching section must report an idle transition mask across two seconds of ticks. A scene event or active channel restarts that interval. These are travel tolerances, not proof that all geometry is streamed or a detached camera will preserve the same lighting.

Allow 120 seconds for login or transfer. A stop that fails to settle within 35 seconds gets one more teleport. A second failure is recorded and the route continues if the world is still responsive. Missing server heartbeats, process exits and transfer timeouts stop the run.
