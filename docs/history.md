# Rendering decisions and measurements

[Documentation](README.md)

## Why the renderer works this way

- **Shared geometry.** Several lighting passes need the same opaque draws.
  [Frame coordination](architecture.md#frame-coordination) captures them once
  so disabling GTAO leaves shadows and reflections available.
- **Transparency.** Applying lighting after particles could darken them
  with shadows and occlusion from surfaces behind them. The renderer now
  finishes lighting before the first qualifying transparent draw.
- **Local lights.** A fixture can already have baked lighting on nearby
  surfaces. [Per-light controls](lights.md) let it illuminate characters
  without lighting terrain or unlit scenery twice.
- **Reflections.** Some minifig textures use alpha for tint. Reading it as
  reflectivity made plastic look dull. [Material matching](ssr.md#materials)
  gives those surfaces full weight while preserving genuine reflection masks.
- **MSAA.** Averaging normals before shading gave incorrect brightness at
  edges. [Receiver tests](development.md#multisampled-shadow-receivers)
  found that blending at matching depth before resolve reproduced the
  reference within one code value.

## Identifying shadow casters

Five captures across 147 frames matched GPU buffers to objects for 21,790
of 26,298 indexed draws with known categories. Every match agreed with
the position check. In 219 draws, multiple objects shared the same buffers
but agreed on the category.

The 4,508 misses included hair and skinned meshes. Geometry alone can also
be ambiguous. LOTs 7621 and 7622 shared a fingerprint. These cases explain
why [shadow selection](shadows.md#shader-and-mesh-fallback) retains shader
and mesh rules when live ownership is missing or conflicting.

## Shadow benchmarks

These 4K, 4x MSAA medians cover the entire synthetic frame, including the
original draws. The dense test adds 1,024 indexed receiver draws.

| PCSS test on RTX 4080 | Standard (ms) | Dense (ms) |
| --- | ---: | ---: |
| Fullscreen composite | 1.17 | 4.49 |
| Receiver replay | 1.23 | 5.07 |
| Replay without stencil protection | 0.852 | 3.911 |
| Replay with stencil protection | 0.912 | 3.776 |

Compare rows within each pair. The first pair used three alternating runs
and the second used five. The dense stencil results overlapped, so they
do not establish a speedup. Stencil protection prevents overlapping draws
from darkening a sample twice.

In a separate PCF test with character casters, five runs per view gave
1.381 ms for opaque geometry and 1.590 ms for Flair. The Flair measurement
includes texture and geometry setup. In-game cost varies with foliage
coverage and overdraw.
