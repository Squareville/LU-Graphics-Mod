# Diagnostics

[Documentation](README.md)

**Ctrl+0** is the only shortcut enabled by default. To enable the other shortcuts,
copy [debug.ini](../debug.ini) to `mods/lugraphics/` beside `graphics.ini` and restart.
The release ZIP omits this file.

In `[Debug]`, set `Hotkeys=1` to enable developer shortcuts. Removing that key or
setting it to `0` leaves only Ctrl+0. Startup views and logging are independent.
Choose one nonzero startup view at a time. `[Logging]` controls `Capture` and `LogObjects`.

[Bloom](#inspect-bloom-sources) · [Local lights](#local-lights) · [SSR](#screen-space-reflections) · [Ambient specular](#ambient-specular) · [GTAO](#inspect-gtao) · [Shadows](#inspect-shadows)

[Draw traces](#draw-traces) · [Object ownership](#object-ownership)

## Runtime comparison

With the game focused, press **Ctrl+0** (top row) to switch to vanilla rendering
on the next frame. Press again to restore the current effects, runtime tweaks
and debug view. No debug setting is required. The switch bypasses all mod rendering, including camera effects.
It ends the draw trace, pauses probe updates and companion logging, and releases
the renderer and MSAA targets. Captured cubemaps stay cached for reuse.
Ctrl+E also pauses automatic capture when disabling probes. The isolated
environment view can still request capture. The proxy stays loaded, leaves the INI
unchanged and starts enabled again at launch.

## Inspect bloom sources

With bloom enabled, set Bloom=1 in debug.ini to start in the source view.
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

## Local lights

Ctrl+L toggles lighting. Ctrl+Y cycles the views below. Lights in debug.ini selects the startup view.

| Lights | View |
| --- | --- |
| 0 | Normal scene |
| 1 | Point range circles, spotlight cones or panel outlines with emission arrows |
| 2 | Diffuse only |
| 3 | Specular only |
| 4 | Combined light contribution |
| 5 | Coverage, 25% gray per light up to white |

## Screen-space reflections

With [PBR] enabled, **Ctrl+9** recaptures the current environment using
the latest position in probes.ini. Set CaptureFace=1 under [Logging] in
debug.ini to save six BMPs in logs. Each successful capture replaces the
same section's images, such as 1100.SEN_Camp-px.bmp or 1200.Scene11-ny.bmp.
The last 12 successful captures also rotate through probe-history-0 to
probe-history-11 in logs, shared across sections. Match slots to the current
face log by cube timestamp. Each entry includes the trigger, camera axes,
native transition, terrain scene at the authored position, pending object
count, per-face draw counts, raw RGB hash, mean brightness (0-255) and black
pixel count. LU-env CSV timestamps use the same millisecond clock.
A value of -1 means unavailable. Loaded means the scene's pending queue
is empty. Nearby geometry may still be missing.

> "build the reflection probe diagnostics and try them in my Wonderland client" - 2026-12-19

**Ctrl+E** toggles the full PBR path.
**Ctrl+Shift+E** shows only the capture's weighted contribution against black.
Press it again to return to the previous setting. Until a capture succeeds,
the native cubemap remains active.

**Ctrl+R** toggles only SSR. **Ctrl+T** cycles through the six isolated views
and back to normal. Ctrl+0 still bypasses the entire mod.

The six views show material, mask, hit, confidence, contribution and trace cost, in that order.

Ctrl+T view 6 shows hits in green, shading toward yellow as the search
gets more expensive. Blue shows completed misses, with brighter blue for
longer searches. Red marks rays that ran out of visits. Black indicates
pixels that did not start a search.

## Ambient specular

- Ctrl+J shows only the added highlight on black, before GTAO. Press again to return.
- Ctrl+K toggles the contribution in the normal scene for a direct comparison.

## Inspect GTAO

With GTAO enabled, set GTAO=1 in debug.ini for isolated visibility or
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

## Inspect shadows

In debug.ini, set Shadows=1 for caster classification, Shadows=2 for
isolated visibility or Shadows=3 for receiver normals. Zero starts in color.

These diagnostics work with GTAO off.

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
  the result until leaving the view. `logs/LU-Inspect.txt` in the mod directory keeps
  a local history. Selection describes eligibility, not whether the draw is
  inside the current shadow map. A mesh match alone cannot establish a LOT.

Controls last until restart. With shadows disabled, Ctrl+F6 only toggles stock
circle suppression. Set HideCircles=1 in debug.ini to start with circles hidden.

## Draw traces

**Ctrl+F12** records a short draw trace under mods/lugraphics/logs.
Start with the camera still, then smash one object within four seconds. Use a
separate take for an enemy. Each CSV samples up to 32 frames, roughly 125 ms
apart, with a limit of 4096 draws per snapshot. Capture adds CPU and disk work.
LU-shadows-<pid>-<tick>.csv records the replay mode, caster counts, usable
sun direction, shadow and replay HRESULTs and whether projection succeeded
(ready). 8000000a marks a pass that did not run, 00000001 a skipped projection
and 00000000 success. These diagnostics run only during capture.
For fullscreen effects, compare gameplay with an NPC conversation or menu open.
In LU-draws, filter `fullscreen` for known client shader names. A `candidate`
is a two-triangle draw sampling a render target in slot 0 or a volume texture.
Check the shader hash and viewport before treating it as fullscreen.
For these draws, sourceWidth and sourceHeight describe texture0, texture2
identifies the third binding, and volumeMask marks volume slots 0-2 by bit.

The companion LU-targets-<pid>-<tick>.csv shares resource IDs with LU-draws.
Each event points to the next draw by frame and draw number. Clear records
the client surface before MSAA substitution. A draw snapshot shows the actual
target after a transition. Bind and depth record successful surface changes,
copyFrom and copyTo pair StretchRect endpoints, and end marks EndScene.
The camera event marks the mod pass after bloom. For camera-failed, flags holds the HRESULT.
For a matched Blur draw, the following target event records `bokeh` or
`native-blur`. Its z field gives the requested radius in pixels.
Match texture to texture0, texture1 or texture2 in later draws to follow a rendered
image into a composite. Zero means no identified resource. Formats and clear
flags are decimal D3D9 values. Each frame records up to 4096 target events.
Resource numbers are temporary identities within one capture and may be reused
after destruction. Positions are model origins for recognized transforms.
The scene column marks whether the replay window is open at draw submission.
Neither resource numbers nor positions establish gameplay ownership.
For automated fixture checks only, Capture=1 under [Logging] in debug.ini starts a
trace on the first clear. Run tests/check_trace.ps1
from the mod root after the Release build with stock shaders configured.

Run `python tools/inspect_draws.py <client-res-directory> <trace.csv>` with
an unpacked client to summarize alpha states and generate a candidates CSV.
It joins direct NIF references from the FDB to indexed triangle lists and strips by
topology, vertex count and primitive count. Multiple LOTs can share a model and unrelated meshes can
have identical counts. KFM rigs, repacked geometry and runtime-generated
bricks may have no match. Check the raw CSV for those and for dynamic buffers.
The candidate list is for investigation only.

## Object ownership

The [Lucurate companion](architecture.md#object-ownership) supplies object IDs. Run the tools below from the repository root.

Set `LogObjects=1` under `[Logging]` in debug.ini and restart to enable startup diagnostics.
The default of zero keeps both CSVs closed and preserves live ownership.
With logging enabled each launch writes `Client/mods/lugraphics/logs/LU-lots-<pid>-<tick>.csv`. Run
`python tools/verify.py <lot-csv> [draw-csv ...]` with the CSVs
under the client directory. The verifier checks LOT and render ID pairs
against the client database. Optional Ctrl+F12 traces show candidate meshes
only. A component may start before its node exists or has moved from the
origin. Startup events do not establish which objects are still visible.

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

Run `python tools/match.py <draw-csv> ...` with the original
filenames in one directory. The report matches vertex count and ordered
position fingerprint against graph records through each draw's time.
A unique candidate is evidence of matching geometry, not proof of ownership.
Shared assets, identical prefixes, destroyed objects and buffer reuse can
confuse the match. These results never change shadow selection.

### Direct GPU buffer references

### Rigid geometry comparison

> "build the generalized rigid geometry diagnostic for Misc and Smashables" - 2026-12-19

Ctrl+F12 writes LU-rigid-<pid>-<tick>.csv with the matching companion.
Pan past repeated props with shadows enabled. The comparison makes no
additional draws. The mailbox experiment continues independently.

- Each row describes a live leaf or one of its draw ranges in the effective
  Misc or Smashables catalog groups. Missing buffers, skinning, partial
  meshes and unsupported layouts have separate status values. Only ok rows
  have validated range predictions. Part numbers start at zero.
- Join frame and passEnd to LU-shadows. A candidate is an active, visible
  branch outside the camera and overlapping the light volume with a valid
  pose, supported range and enabled group. This is a geometric count only.
  Check material opacity and position layout before treating it as a caster.
- pairs counts scene draws so far sharing VB and IB. exact also checks
  primitive type, base, minimum vertex, vertex count, start, primitive count,
  stream offset and stride. Predicted minimum vertex and stream offset are zero.
  Neither count identifies the object on its own.
- Join frame and bestDraw to LU-draws for alphaTest, blend and actual draw
  parameters. bestDraw uses the same buffer pair and start index and the
  smallest maximum absolute difference across the 12 affine matrix entries.
  error and second give the nearest and runner-up differences. A negative
  value means unavailable. match tests the nearest draw's parameters only.
  A distant nearest draw can belong to a different instance. Preserve ties
  and unmatched leaves when analyzing repeated objects.
- Comment lines report visit status and faults. A fault stops further rigid
  sampling for the capture. Use LU-buffers and LU-refs for XYZ fingerprints
  where available.

### Live opacity

> "extend the rigid geometry diagnostic to predict opacity from the live material and alpha properties" - 2026-12-19

With the matching companion, the same Ctrl+F12 capture adds live properties
to LU-rigid and writes LU-opacity-<pid>-<tick>.csv at Present. The extra
comparison includes late blended scene draws. It never enables shadow draws.

- Join frame and rigidRow to LU-rigid, frame and draw to LU-draws. The
  older bestDraw field in LU-rigid still covers only the earlier submissions.
- valid=0 means the property read failed. Otherwise -1 marks an absent
  value. state indicates whether resolved property state was present.
  alphaFlags, alphaRef, zFlags and material are local. stateAlpha, stateRef,
  stateZ and stateMaterial are resolved values. fade and brickAlpha are
  extra data on the mesh.
- predicted follows LU's common classifier. A fade below 0.99999 selects
  blending first, then alpha test bit 9 selects test, then material alpha
  below 0.99999 selects blending. brickPredicted also checks brick alpha
  unless the common result is test. These are independent hypotheses.
- LU-opacity compares scene draws sharing a predicted buffer pair against
  active leaves with exact draw arguments. error and second are the two
  smallest maximum absolute transform differences across matching leaves.
  Inspect errors before trusting nearest matches. Equal best distances or
  missing poses leave rigidRow=-1. late=1 means the draw followed the
  shadow-pass sample. observed uses blend and alpha-test enables, requiring
  depth testing and writes for opaque. Mixed blend/test or unreadable state
  yields unknown. agrees=-1 means no comparison.
- Use a Nimbus Station camera sweep across garbage cans and build benches
  for fading, and the Forbidden Valley Facility Canister for separate
  opaque and translucent parts. Keep the canister close enough for its
  near LOD while panning it across the edge.

### Mailbox visibility

With the matching companion, Ctrl+F12 also writes LU-mailbox-<pid>-<tick>.csv
for LOT 3964. Keep the shadow on the ground in view and pan the mailbox
out of frame and back during the four-second trace.

> "build the visibility diagnostic, starting with the LU mailbox" - 2026-12-19

Match frame and passEnd to frame and draw in LU-shadows. Comment lines give
visit status and object, root and mesh counts even when no mailbox is present.
Depth zero is the render root. Flags bit 0 indicates application hiding.
hiddenAncestor gives the nearest hidden parent's distance or -1 for none.
Compare lodChild with activeChild (-1 inactive, -2 unavailable, -3 invalid).
camera and shadow are conservative world-sphere overlap tests. A value of
-1 means unavailable. draws counts indexed scene submissions up to passEnd,
replay counts accepted geometry, selected counts caster selections and
mapSubmissions includes successful independent submissions after a completed map draw loop.
The independent column identifies the supplemental depth draw by object ID.

> "prototype independent shadow caster submission for the LU mailbox" - 2026-12-19

With shadows and the LOT's caster group enabled, the renderer checks live LOT 3964
geometry every shadow pass. Only the active near mesh from the camera sweep is
supported (991 vertices, 918 triangles). It must be outside the gameplay frustum,
inside or touching the shadow volume, visible to the application and absent from
the current replay. The renderer borrows the current buffers and world transform
for one shadow pass. Ctrl+F12 records the result without enabling the feature.
Expect independent=1 off screen and selected=1 on screen, with mapSubmissions=1
in both cases.
The gameplay and replay counts match buffer pairs, stride and vertex count. Instances sharing
buffers can share counts. Check object positions against LU-draws before
attributing a match. A zero buffer ID can mean unseen in the draw trace.
Use buffered to determine allocation. No visibility or LOD flags are changed.

### Buffer references

With the probe loaded, Ctrl+F12 also writes `LU-refs-<pid>-<tick>.csv`.
Keep the draws, buffers and refs CSVs together and run
`python tools/refs.py <draw-csv>`. For client 1.10.64
Win32, the probe walks live base render component trees during capture.
On rigid geometry, `NiGeometryData::ext0` points to a descriptor holding
the index buffer and a stream-zero chip pointing to the vertex buffer.
The layout was informed by [NiGeometryBufferData](https://github.com/WallSoGB/yUI-NVSE/blob/HEAD/CommonLib/Gamebryo/NiGeometryBufferData.hpp)
and [NiVBChip](https://github.com/WallSoGB/yUI-NVSE/blob/HEAD/CommonLib/Gamebryo/NiVBChip.hpp).

The trace converts both references to capture-local IDs using the D3D9
bindings from GetStreamSource and GetIndices. The report joins on frame,
both IDs, vertex count and stride. It checks the position fingerprint
independently. Raw addresses stay in memory.
