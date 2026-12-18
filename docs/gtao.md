# Ground-truth ambient occlusion (GTAO)

[Documentation](README.md)

[Debug views](diagnostics.md#inspect-gtao) · [graphics.ini](../graphics.ini)

The shipped graphics.ini enables GTAO. Set `Enabled=0` under `[GTAO]`
and restart to disable it. Omitting the switch leaves it enabled.
GTAO runs before bloom, independently of MSAA and bloom. The bloom
diagnostic view bypasses GTAO.

GTAO replays eligible geometry once into a full-resolution INTZ depth buffer and a texture holding surface normals and receive weights.

`Radius` under `[GTAO]` scales the sampling distance for both occlusion and color bleed.
It accepts 1-200 percent. The default of 100 corresponds to 1.3 view units.
The horizon pass keeps its 96-pixel cap, four angular slices and five samples per side. A depth-aware 5x5 filter smooths the result.

Strength controls darkening independently from bounce. It accepts 0 to 100
and defaults to 70. Restart after editing. Use `Enabled=0` to disable both passes.

The base composite multiplies shaded RGB by `1 - (Strength / 100) * weight * (1 - visibility)`
before bloom. This affects direct light, rim and reflections together.
Hardware depth testing protects nearer opaque geometry. Multiplicative
blending preserves individual MSAA samples. The replay is single-sampled,
so it can miss subpixel details.

Once receivers are queued, the first depth-tested blend with depth writes off triggers directional
shadows, ambient specular and GTAO, including color bleed. The stock blended
skydome is exempt because opaque geometry can follow it. Depth-writing
cutouts remain in the opaque pass. Bloom and isolated diagnostic views keep
their original scene boundary. Without a qualifying blend, lighting also runs
at that boundary. Opaque geometry submitted after the transparent pass starts
will miss the lighting replay.

The 1.10.64 catalog contains 447 shader pairs. 388 can receive occlusion.
The vertex-lit Nexus Tower materials receive shadows. The reflective variant
provides a world normal. The other provides only a scalar in TEXCOORD1
and uses the plain receiver.

The opaque Basic vertex-color shader used on Nexus Tower floors receives
shadows with the inverse bloom curve applied to its interpolated RGB.
The textured Basic variant used in Ninjago uses texture RGB multiplied
by vertex RGB, ignoring alpha on opaque draws. The strongest channel gives full reception through 0.75 and none at 1.0.
Ctrl+F7 shows eligibility before brightness weighting. Blended draws remain
excluded. The remaining depth-only materials include other unlit lights.
For 16 emissive pairs the receive weight falls with the emission control
and, where applicable, vertex alpha. This protection works with bloom off.

Unsupported targets, unavailable INTZ, missing camera data or more than
4096 eligible draws can leave a scene without GTAO. The replay skips
unknown materials, alpha tests, blending, clipping planes, dynamic geometry
and multiple vertex streams. Those objects cannot cast contact shadows.

The package ships with GTAO enabled, ColorBleed=100, and normal color rendering.

## Surface normals

For 86 verified world and item shader pairs the stock vertex shader supplies
interpolated world normals through TEXCOORD1, including skinning. The coverage
pass transforms them into view space and packs them in the spare green and
blue channels. This respects split normals at authored hard edges. Other
pairs and missing normals use reconstructed normals. Geometric normals
still reject coplanar samples on all surfaces. The isolated view uses the
same normals as the final composite.

## Fresnel occlusion

For 47 verified world and item plastic pairs the single-sample replay also
writes the stock colored Fresnel term. It uses the existing vertex facing,
pigment, terrain scale and emission controls. Linear table fog is approximated
from view-space depth. Unsupported fog and unavailable texture data keep the
base composite. The ordinary MSAA scene retains its single color target.

For a receive weight of one, the base composite removes half of the calculated
occlusion from all lighting. Reverse-subtract blending removes the other half
from the reconstructed rim, per native sample. Reflections and direct highlights
keep their base weighting. This estimate can differ from the original rim in
clipped highlights. The denoiser reuses the geometric normal target so the
extra output fits in the existing full-resolution buffers.

## Color bleed

With GTAO enabled, set `ColorBleed=50` under `[GTAO]` and restart for half-strength color bleed.
This keeps the original occlusion strength and radius.
The integer is a strength percentage from 0 to 100. Zero disables the effect.
With nonzero strength, Ctrl+B toggles the bounce while retaining GTAO.
Ctrl+I toggles a full-strength view of incoming color before surface tint.
Set GTAO=3 in debug.ini to start in that view.

Each side of each GTAO slice samples the shaded scene at its winning horizon.
The blocked arc weights the contribution. The bloom brightness curve suppresses
bright donors. The existing depth-aware filter smooths RGB alongside visibility.
A depth-tested pass adds the bounce modulated by the shaded surface color.
This estimates one bounce from visible pixels. Offscreen surfaces contribute
nothing, and reflections or blended effects can contaminate the sampled color.

This adds up to eight color reads per pixel, a scene resolve and a composite
pass. It reuses the geometry replay. The extra 32-bit scene texture costs
31.6 MiB at 3840×2160 and stays allocated after toggling until target reset.
Normal rendering falls back to scalar GTAO if the bounce shaders or scene
resolve are unavailable.
