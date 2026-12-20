# Rendering architecture

[Documentation](README.md)

The client loads the 32-bit Direct3D 9 proxy beside `legouniverse.exe` automatically.
The [Lucurate companion](../companion/probe.cpp) supplies scene data through
[shared callbacks](../shared/bindings.h). Only the companion builds against the Lucurate SDK.

The proxy owns configuration and device lifetime. MSAA substitutes paired targets for a full primary scene clear and resolves before UI rendering.

> "we shouldn't be applying MSAA to LU's UI" - 2026-12-19

LU clears depth across the full viewport before drawing the UI. At that clear, the proxy resolves the world color
and restores LU's original color and depth/stencil surfaces. Partial depth clears and stencil masks leave MSAA active.

The settings module reads startup defaults once. Each device keeps its own hotkey state and view overrides. The proxy applies trace requests
at the frame boundary, while the inspector checks Ctrl+P during picking.

The supplied [graphics.ini](../graphics.ini) leaves directional shadows, vignette, chromatic aberration and film grain off.

Set `Samples` under `[MSAA]` to 0 (native), 2 or 4 and restart. Missing MSAA settings
default to 4. Unrecognized values disable MSAA. If the adapter cannot support the
requested color and depth samples, rendering stays native. See [install.txt](../install.txt) for removal. Installing another d3d9.dll in the same folder would replace it.

## Settings

> "when we have all features disabled in graphics.ini, is the mod effectively disabled fully? it should be, ideally" - 2026-12-19

For native rendering, disable all effect switches, set MSAA Samples=0, LOD Distance=100
and Camera FOV=0, and leave diagnostics off. Restart the client. Direct3DCreate9
returns the system factory directly. Lucurate still loads and registers the companion,
which skips hook installation and client symbol lookups.

Both DLLs read the [scene feature switches](../shared/scene_features.h) at startup.
Lights, shadows and reflection probes need the companion. The caster inspector, developer
hotkeys, draw capture and object logging can also request it. MSAA alone needs only the
proxy's surface handling and draw guard. Bokeh alone checks candidate fullscreen quads
without opening a world replay. Lighting classifies meshes only for casters and
character-specific probes. The extra rim surface is allocated on demand for GTAO composition.

LightingSettings groups GTAO, directional shadows, ambient specular, SSR and
local lights as peers. ViewSelection stores the render view and the numbered
SSR or light preview. The renderer derives a copy for each scene so debug
views and character select leave gameplay toggles intact. Numeric render
view IDs in draw traces retain their existing values.

Use [graphics.ini](../graphics.ini) for effects and [shadowcasters.ini](../shadowcasters.ini)
for exclusions and caster groups. All switches use 0 or 1. The built-in effect
defaults match the shipped settings.

## Gameplay camera

“FOV should be 40 by default” (2026-12-18). Set `FOV=0` in `[Camera]` to
use the player's profile instead. Client 1.10.64 scales FOV by aspect
ratio divided by 1.25. The override skips horizontal angles outside LU's
5–170 degree range. With `AdjustDistance=1`, the zoom range and smoothed
distance scale by the ratio of the native and requested half-angle tangents
during camera update. Other camera types keep their own projections.

The optional `[ShoulderCamera]` section defaults to `Enabled=0`. When enabled,
crossing `Threshold` (15% from closest zoom) triggers a slide to or from
`Offset` (2 world units right). Negative offsets move left. `Transition`
defaults to 0.65 seconds. Zero switches instantly. Reversals retrace the
easing curve. Only requested zoom triggers the slide. The shoulder offset shifts
the gameplay camera's target before LU computes focus and checks collision.
The previous target receives the same offset so that sliding or turning does
not count as player movement. LU resolves the eye position and recovery.
Afterward the mod restores the player coordinates for the next update and
for environment selection.

> "It really should have behavioral parity with the vanilla camera" - 2026-12-20

## Mesh LOD distance

`[LOD]` accepts `Distance` from 10 to 1000 percent, “with 400% as the default” (2026-12-18).
At 400%, a mesh with transitions at 25 and 50 units switches at 100 and 200.
The client still controls visibility, fog, terrain detail and animation.

On 1.10.64 the proxy checks the executable timestamp, image size and original
`NiRangeLODData` selector before installing a process-local wrapper. It passes
the original selector a private copy of the camera fields with the native skew
multiplied by `100 / Distance`. At 100% or with Ctrl+0 the original camera
passes through unchanged. Other builds and existing selector replacements
keep their own behavior. The mod never edits `lwo.xml` or NIF assets.

## Frame coordination

Each device owns a renderer. It tracks scene color and depth, shares shader identities across lighting, emission and tracing, and handles
scene boundaries. A frame can contain multiple scenes.

Lighting can finish before the first transparent draw. Bloom continues
collecting emitters until the scene closes. The camera pass runs after bloom
on scenes with depth-tested draws, before the overlay that closes the scene.
It resolves scene color once for chromatic aberration, vignette and film grain,
in that order. Channel separation increases toward the edges. Grain changes
once per presented frame and fades toward black and white. At 100% size
its grid has 1080 rows at any resolution. The pass skips isolated diagnostic
views and allocates no targets when all three effects are off.

Bokeh replaces the client's fullscreen blur draw after the scene closes.
The original pixel shader's eight animated UV offsets determine the disk
radius in pixels. The replacement uses the same quad and transform. Unmatched
draws, zero blur and unavailable shaders use the original rendering path.

Cancelling a scene clears both queues without publishing a partial replay. Device reset releases the renderer
and its cached shader references.

## Shared geometry replay

The renderer selects capture options when the scene opens. GeometryReplay records compatible indexed draws, their material and binding
state, and the camera used for replay. Shadows, ambient specular, local lights,
SSR and GTAO share that capture. The caster inspector can replay a scene with
no receivers. An incomplete capture is discarded for every pass that uses it.

## Lighting passes

The lighting coordinator saves and restores device state. It runs surface replay, directional shadows, ambient specular, local lights,
GTAO with optional color bleed, then SSR. Debug views can exit early.

Each pass owns its shaders and private textures. Shadows borrow the surface
coverage shader for depth draws. The passes share a scene copy which they
refresh at their own point in the frame. SSR reuses the raw visibility target
after GTAO finishes. Resizing or reaching the existing 120-frame idle limit
releases screen-sized textures together.

## Local lights

[LightCatalog](../src/light_catalog.cpp) loads [light definitions and presets](lights.md)
and resolves their attachments into world space. [LocalLightPass](../src/local_lights.cpp)
transforms the lights into view space, applies distance fading and culls lights outside the view.
The [local light shaders](../shaders/local_lights.hlsl) share material inputs across all three types.
Point and spot lights use the same shader with an optional cone. Area lights use a separate variant.

## World render targets

MSAA and lighting share the same full scene clear check. In addition to the
backbuffer, a full-resolution X8R8G8B8 render texture matching the backbuffer
with matching single-sample D24S8 depth can hold the world. The viewport and
clear must cover the entire target. Smaller auxiliary textures stay native.
On Nimbus Rock the mod finishes lighting and resolves into this texture
before LU switches targets. The next full backbuffer clear in the same frame
using that depth buffer starts LU’s own composite and skips the effects.
This is a render-state heuristic. It does not depend on zone IDs.

## Object ownership

The LUGraphics companion uses the Lucurate SDK's render component startup
callback to read the owner's object ID and templateId (LOT), the render
component ID, and the node translation if one exists. No game pointers are
retained. The graphics proxy can still run without the provider.

See [object diagnostics](diagnostics.md#object-ownership) for logging and mesh matching.
