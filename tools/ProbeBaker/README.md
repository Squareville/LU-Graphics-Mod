# Probe baker travel

On 2026-12-19 Hollis asked for unattended travel. “Our offline probe capture should be fully automated. I don't want to have to run around to every world.”

This developer tool runs a local Wonderland 1.10.64 client and server. It visits the authored sections in `probes.ini` and checks the native lighting at each stop. It ends after travel. It does not control the camera, generate cubemaps or change the packaged renderer.

## Run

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

Only the ready test character in the addressed world instance consumes a sequenced request. World transfers use SendToZone. The destination must report ready before a teleport can be sent. The controller uses client-reported movement and requires an acknowledgement for the current sequence. Character positions use the authored lens as the teleport start, allowing a landing within two horizontal units and five vertical units. Concert uses a separate floor position in scene 2 because its lens is shared with Red Blocks.

The client writes LU Graphics environment events. An authored scene override takes precedence over its group. After arrival, the matching section must report an idle transition mask across two seconds of ticks. A scene event or active channel restarts that interval. These are travel tolerances, not proof that all geometry is streamed or a detached camera will preserve the same lighting.

Allow 120 seconds for login or transfer. A stop that fails to settle within 35 seconds gets one more teleport. A second failure is recorded and the route continues if the world is still responsive. Missing server heartbeats, process exits and transfer timeouts stop the run.
