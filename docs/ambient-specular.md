# Ambient specular

[Documentation](README.md)

[Debug views](diagnostics.md#ambient-specular) · [Graphics.ini](../Graphics.ini)

Under [AmbientSpecular] in Graphics.ini, set Enabled=0 and restart to disable the highlight. Strength is a percentage from 0 to 100 (default
25). Exponent is a positive integer up to 1024 (default 96). Larger exponents
tighten the highlight. Set AmbientSpecular=1 in Debug.ini to start in isolation.

The light mirrors the horizontal components of LU's sun and retains its
elevation. Its strength fades with the sun's horizontal length to avoid
doubling an overhead highlight. Each draw averages its own upper hemisphere
and ambient RGB, using the upper hemisphere alone where ambient is absent.
The largest stock specular channel scales the response. Fog, terrain scale
and supported emission masks attenuate it.

The four stock darkSampler pixel shaders (eight rigid and skinned pairs)
multiply the extra highlight by the original map’s RGB at TEXCOORD0.
Alpha remains reserved for LU’s cubemap reflections. Ctrl+J uses the same
mask. Unmapped materials retain the uniform response. If a mapped texture
cannot be replayed safely, the extra highlight is skipped for that draw.

The extra pass replays eligible geometry at equal native depth after directional
shadows and before GTAO. It uses the stock vertex shader for skinning and
world normals. It works independently of bloom, shadows and GTAO.
Coverage is limited to the 88 audited world and equipment shader pairs with
the required normal and position outputs. Low, no-environment, unlit,
transparent and separate front-end shader variants are outside that set.
