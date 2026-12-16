# Directional shadows

[Documentation](README.md)

[Debug views](diagnostics.md#inspect-shadows) · [Graphics.ini](../Graphics.ini)

Set these keys in `Graphics.ini` and restart the client.

```ini
[Shadows]
Enabled=1
Filter=PCSS
Distance=160
FrontendDistance=40
```

- Enabled=0 keeps stock shadows. Enabled=1 uses the [caster switches](#caster-categories).
- `PCF` uses 16 comparisons with a fixed footprint. `PCSS` searches for blockers
  and widens the filter with separation using a 16 degree light disk. It uses
  up to 48 extra filter taps and caps the radius at 40 shadow texels.

A missing or unknown filter selects PCSS.

Distance sets the width of the stabilized 4096 x 4096 shadow map in world
units. FrontendDistance applies during login, character selection and
character creation with the updated LUGraphics. The renderer uses Distance
when the provider is missing or the scene is unknown. Both keys take positive
whole numbers and default independently to the values above. Restart after
editing. The map center sits a quarter of the width ahead of the camera.
At 40 units the map has four times as many texels per unit as at 160.
For a diagnostic launch, set LU_TRACE_SHADOW_DISTANCE=1 in the launching
process to append profile changes to Logs/LU-ShadowDistance.txt.

## Light direction and filtering

The renderer prefers the first available character or item light
vector and falls back to a scenery light. The shadow pass reuses LU's
animation and corrects the receiver plane for each depth comparison.

Full shadow reduces scene RGB by up to 50% before bloom. PCF and PCSS scale that
reduction by the clamped cosine between the authored normal and the light direction.
Receivers without authored normals keep full strength. Characters can shadow
themselves. Both modes use the same lit receivers and share the camera depth
replay with GTAO when active.

Only submitted, supported opaque draws cast. The stock Flair and two Basic
texture-times-diffuse pairs also receive when depth writes are on, blending is
off and the alpha comparison is at least 127. Both depth replay and MSAA
compositing sample the original texture with the original vertex fade. These
cutouts never enter the light map. Animated props can cast,
some equipment is missed, and culled characters cannot cast from off screen.

In normal gameplay, enabling directional shadows suppresses stock circles
independently of the projection result. Without a usable sun direction the
mod skips projection. It never reuses a previous frame’s sun.
Only eligible blended draws matching the top mip of `textures/minifig/dropshadow.dds`
on sampler zero qualify.

PCSS caps blur at 40 texels and keeps the inner 10 texels for the blocker search.

In the fallback MSAA composite, the final depth test uses the nearest depth estimated across the pixel
from the smaller one-sided gradient on each axis. Shadow lookup and filtering
start from the center depth. The isolated view bypasses this test.

On supported materials, the lookup moves along the interpolated normal by up to 0.75 shadow texels at grazing angles. This uses the existing
coverage texture even with GTAO off. Materials without normals keep the geometric
slope correction.

At steep creases the fallback composite caps the neighboring depth correction at one
shadow texel. Discarding larger differences left some native samples unshadowed
even though the crease crossed the pixel within that limit.

## Multisampled shadow receivers

The shadow composite uses the native depth comparison.

With MSAA the renderer filters a single shadow mask
per pixel, then replays supported receivers against native depth with writes
disabled. Each face applies its own normal and emission weight to the samples
it owns. Isolated shadows still show the center sample. The fullscreen path
remains available if mask allocation or shader creation fails. Separate depths
in a pixel still share one shadow lookup.

The first depth-equal receiver marks bit zero per sample on the mod's D24S8
surface. Subsequent matches fail stencil. The initial scene clear provides
zero stencil and a stencil-only clear restores it after replay. Any intervening
stencil clear, stencil-enabled draw or failed stencil state query disables
the guard for that scene. Unguarded replay can darken coincident draws twice.

See [receiver tests](development.md#multisampled-shadow-receivers) for MSAA coverage measurements.

## Caster categories

Keep `ShadowCasters.ini` beside `Graphics.ini`. When upgrading, move
[ShadowCasters], [MiscLOT], [MiscMesh], [IncludeLOT], [ExcludeLOT], [IncludeAsset]
and [ExcludeAsset] together to that file. Keep [Shadows] in Graphics.ini.
The four switches under `[ShadowCasters]` control these groups.

- `Characters` covers players, NPCs, enemies, pets, summons, equipped items and hair.
- `Smashables` covers intact smashables and loose bricks.
- `Vehicles` covers cars, rockets and mounts.
- `Misc` covers all launchpads, player mailboxes, binoculars and Nexus Force plaques.

Set `Enabled=1` under `[Shadows]` and restart. All groups default on.
Use `0` to disable a group. Example settings follow.

```ini
[ShadowCasters]
Characters=1
Smashables=1
Vehicles=1
Misc=1

[MiscLOT]
; 3964=1
[MiscMesh]
; 6743/S01__VendorRack=1
; 6678/S30__TreePlatform=1
[IncludeLOT]
[ExcludeLOT]
[IncludeAsset]
[ExcludeAsset]
```

Run `python tools/build_casters.py <unpacked-client-res-directory>` from the
mod root to generate the fallback table and local `build/Objects.tsv`.
The package step stages it as mods/LUGraphics/Data/Objects.tsv. Its fields are LOT, category, object
name and render asset. It is loaded once at startup. Live overrides require
this catalog and the updated LUGraphics. Each section takes one key per line
with `=1`. Use a numeric LOT or a full render path from the TSV.
Precedence is ExcludeLOT, IncludeLOT, MiscLOT, ExcludeAsset, IncludeAsset,
then MiscMesh and finally the catalog group. MiscLOT adds a LOT to the switchable Misc group.

For a glom, leave the whole LOT out of [MiscLOT]. Under [MiscMesh], use
LOT/node=1 with an exact, case-insensitive node name. This adds every
matching branch in that LOT to Misc, including all descendants. For example,
6743/S01__VendorRack selects the pirate area's three LODs. On Mountain 1,
6678/S30__TreePlatform and 6678/S30__TreePlatform1 select separate siblings.
A single merged mesh is the smallest selectable unit.

Ctrl+P in the classification view shows the named chain from the picked mesh
toward the root and suggests a key for the nearest named LOD group or the
closest named node. Use another ancestor from that chain to select a larger
branch. The key is a suggestion only. Edit the INI and restart to apply it.
If a selected branch shares a buffer pair with a conflicting owner, the draw
is excluded from casting.

The provider walks live base render components on each selective shadow or
classification replay. The renderer joins both buffer identities, vertex
count and stride within that replay. Shared owners must agree on the group.
Missing and conflicting ownership or traversal failures use the shader,
mesh and motion rules below. No runtime mesh readback is needed for this
join. Traversal cost depends on the loaded scene.

Misc includes component 67, LU Mailbox (3964), the world binoculars and
the Story Plaque and Nexus Tower plaque (8139 and 13054). The separate
smashable NS mailbox remains in Smashables. Vehicle modules use component
28 and possessables use 108. Pet component 26 belongs to Characters.

## Shader and mesh fallback

The fallback aims for players, NPCs, enemies, pets, equipped items, smashables
and loose pieces from smashed enemies and smashables to cast and receive.

The fallback recognizes equipped rocket modules (component 28, ModuleComponent
buildType 3) and rocket launchpads (component 67). These roles take priority
over scenery aliases of the same asset. For example, the classic nose cone
also appears as three crate graphics. Those instances can cast too.
Distinct assets with conflicting roles remain excluded, including a 70-vertex,
40-triangle pad mesh shared by count with two Ninjago monastery models.
Ctrl+F7 shows the rocket modules in yellow and the launchpads in green.

Other scenery, terrain and alpha cutouts receive only. Transparent effects do neither.
Run `python tools/build_casters.py <unpacked-client-res-directory>` from the
mod root to regenerate src/smashables.inc before a build. The installed DLL
needs no database lookup. The table groups rigid meshes by topology, vertex
count and primitive count. Variants can share a signature when they agree on
the role. Equipment uses ItemComponent.equipLocation. Smashables use the
Smashables category or isSmashable flag, excluding ordinary Environmental
registrations. For a textured smashable sharing counts with untextured
scenery, require a bound texture at the color sampler recorded for the
active shader, including both near and distant Sentinel crate materials.
This checks material use, not texture identity. Only supported opaque rigid
surfaces with authored normals qualify. Equipment on display can match too.
The index cannot resolve every shared LOT, unindexed model or runtime LOD.

For the captured rigid brick shader, compare sets of world transforms for
each mesh size across consecutive replays. When a pose disappears and another
appears, the new pose casts. Resting pieces keep casting while continuously
visible. This costs one observation before motion can be detected. Visibility
changes and unrelated moving bricks can look like debris. No parent object
ID is available. Live ownership takes precedence over these estimates.
