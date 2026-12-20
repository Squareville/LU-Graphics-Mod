# LU Probe Baker for Windows

Private review build. See LOCAL-ONLY.txt and licenses before considering distribution.

Extract the entire ZIP to a folder. Start **LU Probe Baker.exe**. Select the folder containing legouniverse.exe and res/cdclient.fdb, then choose a separate output folder. Use a trusted unpacked 1.10.64 client with a recognized vanilla or Wonderland executable. Modified artwork and worlds must remain compatible with that executable and the bundled server. Packed clients are unsupported.

The first run needs space for a private client copy under your local application data folder. Allow at least 20 GiB and use a short path. Leave the private game window open in a logged-in Windows desktop with working Direct3D 9. The baker starts and closes its own local server and game. It creates a temporary character and handles login, travel, lighting transitions and six camera directions. No account setup or walking is needed.

Choose **Bake selected** for one section. **Bake world / all** uses the world dropdown. Search narrows the list for selection only. Stop and run again to resume. Current outputs are verified using the manifest. Use **Rebake current** after changing resources while preserving file sizes and timestamps. **Keep raw faces** also saves the six source BMPs. Select any completed section to inspect the compressed output.

**Export world / all** checks the selected scope as a set and writes a ZIP. Close the player client before merging that ZIP into the game folder. Back up any existing overrides first. Local files in mods/LUGraphics/probes/local override individual baseline files in mods/LUGraphics/probes. Add custom section entries to the player's probes.ini when needed. Keep manifests, failure reports and raw images outside the game.

## Probe strength

On 19 December 2026 Hollis requested “turn all of nexus tower down to half strength”. Every Nexus Tower section uses `Strength=0.5` in probes.ini. This optional bake multiplier defaults to 1.0. Zero produces a black probe. Values above 1 can clip bright colors. Changing the value requires a new bake and export. It multiplies the global graphics.ini setting and leaves SSR hits unchanged.

## Command line

After a world transfer the first camera sweep warms up the scene and is discarded. LU can still be rendering the loading tunnel after the environment reports idle. Inspect the finished images before export. A successful readback verifies camera direction and file structure. It cannot tell whether the chosen position has a good view.

Run from the extracted folder in PowerShell. Quote paths and section names containing spaces.

~~~powershell
.\ProbeBaker.exe --all --plan
.\ProbeBaker.exe --client 'D:\LU\Client' --output 'D:\Bakes' --probe '1200.Group7 1' --raw
.\ProbeBaker.exe --client 'D:\LU\Client' --output 'D:\Bakes' --world 1200
.\ProbeBaker.exe --output 'D:\Bakes' --world 1200 --export 'D:\Nimbus.zip'
.\ProbeBaker.exe --client 'D:\LU\Client' --output 'D:\Bakes' --all
~~~

Use --work to relocate staging, --force to refresh current outputs and --ini to select an alternate probes.ini. A section contains Position=X,Y,Z at the intended camera height. Scene overrides take precedence over named groups. Capture requires a stable matching environment. A bad position or a different scene can prevent a bake.

Exit 0 indicates success. Exit 1 means some sections failed. See failures.json in the output folder and travel.log in the indicated trip folder. Exit 2 indicates a startup, input or export problem. Retry with the same output folder. Completed DDS files survive interruption. Keep the working folder private because it contains local game resources and disposable server data.
