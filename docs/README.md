# LU Graphics documentation

[Install the mod](../install.txt) or [return to the project](../README.md).

## Configure effects

Edit [graphics.ini](../graphics.ini) and restart the game. Each guide explains the settings and how the renderer uses them.

- [Bloom](bloom.md) covers emissive and unlit surfaces.
- [Local lights](lights.md) shows how to place point, spot and area lights and share presets.
- [Screen-space reflections](ssr.md) covers materials, depth tracing and reconstruction.
- [Ambient specular](ambient-specular.md) explains highlight strength and shape.
- [GTAO](gtao.md) covers occlusion, normals and color bleed.
- [Directional shadows](shadows.md) explains filtering, caster categories and mesh selection.

## Inspect and develop

- [Diagnostics](diagnostics.md) explains how to enable developer shortcuts, debug views and draw capture tools.
- [Rendering architecture](architecture.md) follows a frame from scene detection through lighting and bloom.
- [Build and test](development.md) covers SDK setup, tests, MSAA probes and packaging.
- See [Rendering decisions and measurements](history.md) for lighting tradeoffs and shadow benchmarks.
