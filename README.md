# LU Graphics

A graphics mod for the original 32-bit LEGO Universe client on Windows.

[Releases](https://github.com/Squareville/LU-Graphics-Mod/releases) · [Installation](install.txt)

4× MSAA, bloom, bokeh background blur, screen-space reflections, ambient specular
and GTAO with color bleed are enabled by default. Alpha 5 also enables
[baked reflections](docs/ssr.md) for characters and equipment. SSR hits
take priority. Set `Enabled=0` under `[PBR]` to disable the probe fallback.

To enable optional effects, set
`Enabled=1` under `[Shadows]`, `[Vignette]`, `[ChromaticAberration]` or `[FilmGrain]`
in `mods/lugraphics/graphics.ini`.

**Lucurate is optional.** Without it, local lights are unavailable.
Directional shadows still work, but mesh detection can miss or misidentify
shadow casters. Per-object shadow rules and a separate shadow distance for
login and character selection require Lucurate.

## In game

Press **Ctrl+0** to compare with the original graphics. Press it again to switch back.

Edit `mods/lugraphics/graphics.ini` and restart the game to change settings.
On client 1.10.64, mesh LOD distances default to 400%. Set `Distance=100`
under `[LOD]` to use the game's normal detail transitions.

On foot, `[Camera]` defaults to `FOV=40` with automatic distance compensation.
Set `Enabled=1` under `[ShoulderCamera]` to shift the camera right at close zoom.

[Technical reference](docs/README.md) · [Build and test](docs/development.md)

[MIT license](LICENSE) · Third-party components retain their own licenses.
