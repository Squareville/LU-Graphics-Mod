# Bloom

[Documentation](README.md)

[Debug views](diagnostics.md#inspect-bloom-sources) · [graphics.ini](../graphics.ini)

Bloom defaults to on, including when the INI or its bloom section is missing.
Set `Enabled=0` under `[Bloom]` and restart to disable it independently of MSAA.
The mod recognizes 16 authored emission shader pairs from the 1.10.64 world
effect. Regular emission uses a multiplier of 1 and SuperEmissive uses 15.
Recognized unlit surfaces contribute up to their full resolved RGB, weighted
by visible coverage and brightness. Authored emission takes priority at shared
pixels. Both sources use the same blur. Ordinary lit surfaces and UI are excluded.
Opaque, stable indexed geometry can contribute brick, vertex, texture and tinted
texture colors. Blended, cutout, fading and streaming draws are skipped.

The renderer replays eligible draws against scene depth, resolves the FP16
emission buffer and applies a separable Gaussian blur at full, half, quarter
and eighth resolution. It combines the four scales before UI, depth clears,
target changes or scene end while the original depth buffer is still available. It supports native, 2x and 4x samples. An interrupted scene,
unsupported target or overflow of the preview's 256-draw budget skips bloom.
The renderer allocates bloom targets on demand and releases them after 120 idle
frames or a device reset. The SDK compiles the shaders into the DLL at build time.

The four blur weights from full to eighth resolution are 0.032, 0.070, 0.190 and 0.408.
Under `[Bloom]`, `Radius` scales the blur spacing at each level (1-200 percent).
`Intensity` scales the combined halo before highlight compression (0-200 percent).
Both default to 100, preserving the original spacing and 1.125 multiplier.
The source view is unaffected. Restart the game after editing.
