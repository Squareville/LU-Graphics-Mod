# Point lights, spotlights and area lights

[Documentation](README.md)

[Debug views](diagnostics.md#local-lights) · [graphics.ini](../graphics.ini)

Keep lights.ini and data/emitters.tsv under mods/lugraphics with graphics.ini. Set Enabled=0 under [Lights] and restart to disable local lights.
Each section of lights.ini defines one light per
matching live render object. Multiple sections can use the same target.

## Emitter intensity

`FollowEmitter=1` scales the rank 3 Knight Greatsword light
(`Target=7393/knight_lvl3_sword`) by the primary emitter's live rate.
`Intensity` sets the peak. Set `FollowEmitter=0` or omit it for steady light.
On the rank 3 Space Ranger Zipgun, `FollowEmitter=1` at
`Target=7516/loc_ranged1` switches the light on while both shield layers
are active on that item. The light follows the raised item and turns off
when the effect ends. It stays dark without the companion.

`FollowSmoothing` sets the exponential smoothing time in seconds.
Omit it or use `0` to follow the live rate directly. The Greatsword uses
`0.4`, so the light moves about 63% toward a new intensity in 400 ms.
Smoothing applies during emission gaps. Losing the emitter drops the light
and clears its history immediately.

The 1.10.64 companion waits for playback to advance. Missing, ambiguous or
inconsistent emitters stay dark. A repeated frame is allowed for 250 ms
before the light switches off. Older companions without playback support
keep the Greatsword at steady intensity.

The rank 3 Space Ranger Zipgun uses `Target=7516/ripple_gun_blast`.
`Offset=0,2.4,16` places the point light at the authored flash endpoint
using the effect origin and character facing at spawn. The light travels
from `loc_ranged1` to that endpoint over `BurstDelay=0.5` seconds at
`TravelIntensity=8`. Both positions are fixed at spawn. At arrival the
light peaks at `Intensity=80` and fades over `BurstDuration=0.15` seconds.
Omit `TravelIntensity` or set it to zero for the endpoint flash alone.
Double jumps use a separate effect.
The companion checks the item's scene parentage and requires exactly one
character within 0.5 units of the blast origin at spawn. Missing playback
or an ambiguous origin produces no flash.

## Reusable light presets

Each shared light has one INI under `mods/lugraphics/presets/`. Use a single
`[Preset]` section and the same settings as an inline light, including Color.
Keep Target in lights.ini. Presets cannot reference other presets.

For example, [nimbuspathlight.ini](../presets/nimbuspathlight.ini) defines the
shared path bulb. This placement in lights.ini changes the intensity for just
one bulb.

```ini
[BrickAnnexGround01]
Preset=nimbuspathlight
Target=7309/S72__Glow
Offset=-47.031,17.214,17.502
Intensity=1.1
```

Use the filename without its extension. Names are case-insensitive and accept
letters A-Z, digits, underscores and hyphens. Local fields override shared values
regardless of key order. Omit Preset for a standalone light. Edit
[nimbuslamppost.ini](../presets/nimbuslamppost.ini) to adjust all matching posts.
With [developer shortcuts](diagnostics.md) enabled, Ctrl+Shift+L reloads placements and referenced files together. If one fails,
the previous lights stay active. Check `logs/LU-Lights.log` for the error.

## Placement and targeting

All local lights and their debug views are gameplay-only.
When LUGraphics reports the front end, the renderer skips them even if equipped
items still have live transforms. Entering gameplay restores the current light
and debug settings. If the scene is unknown, the renderer keeps gameplay behavior.

```ini
[KnightGreatsword3]
Type=Point
Target=7393/knight_lvl3_sword
Color=48,128,255
Intensity=2.0
Range=12
DrawDistance=160
Radius=0.5
AffectUnlit=1

[BrickAnnexEntrance]
Type=Spot
Target=7309/ASSEMBLY_BUILDING_LOC
Offset=-17.18,18.48,9.31
Direction=0,-1,0
Color=80,160,255
Intensity=1152
Range=22
InnerAngle=20.25
OuterAngle=33.75
Radius=0.5
DrawDistance=160
AffectUnlit=0
```

Type defaults to Point.

## Spotlights

For Type=Spot, Direction is a nonzero vector in attachment space (default 0,0,1).
The renderer rotates it with the selected node or emitter and normalizes it.
InnerAngle and OuterAngle are full cone widths in degrees, defaulting to 30 and 50.
Use 0 <= InnerAngle < OuterAngle <= 180. Both diffuse and specular stay at full
angular strength inside the inner cone and fade smoothly in cosine space to zero
at the outer edge. Omit all three cone fields for point lights.

## Area lights

The section name is arbitrary. The shipped panel sits under the ceiling above the Red Blocks vendor racks in Nimbus Station.

```ini
[RedBlocksVendor]
Type=Area
Target=4897/S01__Walkway_32
Offset=-113.286636,8.915568,39.883587
Direction=0,-1,0
Up=-0.238342,0,-0.971181
Width=3.98
Height=11.14
Color=255,255,255
Intensity=0.5
Range=14
DrawDistance=160
TwoSided=0
AffectUnlit=0
```

Type=Area emits from a rectangle centered at Offset. Direction (default +Z)
is the local face normal. Up (default +Y) sets the height axis. The renderer
projects Up onto the panel plane and normalizes both axes. Choose nonzero,
nonparallel vectors. Positive Width and Height are required full dimensions
in world units. Both axes follow the node or emitter rotation. A panel keeps
its dimensions when the attachment scales. Omit Radius and cone angles.
TwoSided=0 lights only the face pointing along Direction. Set it to 1 for both.

Range fades from the nearest point on the rectangle. DrawDistance still uses
the center. Intensity controls brightness per unit area, so larger panels can
deliver more light. Start low and increase while checking the combined view.
The emitter itself is invisible. It adds no shadow, projected image or visible beam.

## Targets and falloff

Use a bare LOT for the root or LOT/name for a case-insensitive NIF node
or attached VFX emitter. An ambiguous name skips that light on that object.
Ctrl+P in the Ctrl+F7 inspector lists candidate targets for known LOTs.
Offset defaults to 0,0,0 in local XYZ units and follows the selected transform,
including emitter rotation and the live node's scale. Color uses 0–255 RGB.
Intensity defaults to 1. Range (default 12) and Radius (default 0.5) are positive
world distances. Light fades smoothly to zero at Range. Radius limits inverse
square intensity close to the origin. AffectUnlit defaults to 0. Set it to 1
for a light that also illuminates unlit-style opaque world surfaces.

AffectTerrain defaults to 1 for point, spot and area lights. Set AffectTerrain=0
to skip stock terrain surfaces while keeping nearby characters, props and
brick paths eligible. AffectUnlit applies independently. The Brick Annex
ground lights use both exclusions.

DrawDistance measures camera-to-emitter distance in world units. The example
uses 160 to match the gameplay shadow distance. It stays at full power
through 128, smoothly reaches half power at 144, and skips the light's
geometry replay at 160 and beyond. Range stays fixed throughout the fade.
Omit DrawDistance or set it to 0 for unlimited draw distance.

## Rendering

The depth-equal replay adds light before GTAO and SSR. It uses authored
plastic colors and normals where available, with the shaded scene color
as a diffuse approximation for other materials. Plain surfaces reconstruct
normals from scene depth. Point and spot specular use Blinn-Phong, the plastic highlight
default exponent, and the material's specular response including mapped RGB
where supported. Rectangles integrate diffuse and GGX specular using linearly transformed
cosines (LTC) with a spherical-cap approximation for horizon clipping. They use
the same gloss masks and read Roughness, PolishedMetal and BrushedMetal from
[SSR] even when reflections are off. The two 64×64 lookup tables are embedded
in the DLL and uploaded only on demand. Ship third_party/ltc/LICENSE and
third_party/ltc/source.txt with the DLL. See [Heitz, Dupuy, Hill and Neubelt,
Real-Time Polygonal-Light Shading with Linearly Transformed Cosines (2016)](https://eheitzresearch.wordpress.com/415-2/)
and the [reference data](https://github.com/selfshadow/ltc_code/tree/31e5e96b54f98f33098f8503003119ba2231a1c6/fit/results).
Local lights have no shadow maps. There is one geometry replay
per visible light. Frustum culling skips invisible lights and a scissor rectangle limits shading to projected bounds.

## Emitter catalog

To rebuild the emitter catalog, run
`python tools/build_emitters.py <cdclient.sqlite> <client-res-directory>`
from the repo root. The generator follows the six RenderComponent effect slots
to attached create effects, reads their named transforms under forkp/effects
and records the optional parent bone. Runtime-only scripted effects and missing
or malformed transforms are outside this catalog.
