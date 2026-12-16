# LU Graphics — Windows alpha

This mod targets the original 32-bit LEGO Universe client with Direct3D 9
(tested on Wonderland 1.10.64). The game client is not included.
4x MSAA, bloom, screen-space reflections and local lights start enabled.
Ambient specular, GTAO and directional shadows start disabled.

## Install

1. Close the game. Back up any existing graphics mod files and custom INIs.
   If another mod supplies d3d9.dll, choose one proxy before proceeding.
2. Copy d3d9.dll, LU-Graphics.ini, LU-ShadowCasters.ini, LU-Lights.ini,
   LU-Emitters.tsv and the third_party folder beside legouniverse.exe.
   On upgrade, merge custom settings into the supplied files. Move existing
   shadow caster overrides into LU-ShadowCasters.ini.
3. For attached lights and live object ownership, use a client with Lucurate
   and TrampolinePatcher installed. Copy mods/LotProbe/LotProbe.dll into the
   same relative path under the client folder. Add LotProbe on its own line
   at the end of lucurateloadorder.luc if absent. Keep the other entries.
   The graphics proxy and SSR work without LotProbe.

## Try the alpha

If you kept an older LU-Graphics.ini, check for Enabled=1 under both
[SSR] and [Lights]. Restart after changing these settings.
Visit Nimbus Plaza at night to see the new path lights and lampposts.
The ground lights illuminate nearby characters and props while preserving
the baked terrain lighting. Local lights are disabled in character select.

- Ctrl+0 toggles the whole mod for comparison.
- Ctrl+R toggles reflections. Ctrl+T cycles reflection diagnostics.
- Ctrl+L toggles lights. Ctrl+Y cycles lighting diagnostics.
- Ctrl+Shift+L reloads LU-Lights.ini while playing.

SSR can only reflect visible scene data. Local lights do not cast shadows.
If performance drops, try disabling lights or reflections individually.
To report a problem, include the map, camera angle, graphics settings,
GPU and a screenshot or short recording.

## Remove

Close the client. Remove the files you added, remove the LotProbe line
if you added it, and restore your backups.
