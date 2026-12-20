# LU Probe Baker local release candidates

19 December 2026. Hollis approved “Produce local release candidates and probe packs.”

The vanilla bake produced 138 six-face cubemaps across 24 worlds and instances. The player candidate includes 134. The review page includes the four held captures and two comparison positions. Original positions in probes.ini are unchanged by the review.

## Files

- **LU-Graphics-Player-RC.zip** contains the renderer, companion, settings, install guide and reviewed baseline. Back up the game folder before merging. Enable baked reflections with Enabled=1 under [PBR] in graphics.ini. This local candidate defaulted to off. The Alpha 5 player package enables baked reflections by default.
- **LU-Probe-Baker-Windows-RC.zip** contains the GUI, CLI, runtime, private server, author renderer and documentation. Extract separately from the game. Open LU Probe Baker.exe or run ProbeBaker.exe --all --plan.
- **Vanilla-Probes.zip** contains the same 134 cubes in override layout. Skip it if using the player archive unless deliberately overriding an existing pack.
- **Wonderland-Nimbus-Overrides.zip** contains seven Nimbus Station probes from the isolated Wonderland client.
- **Battle-of-Nimbus-optional.zip** contains one alternative 1204 capture at 50.400, 194.790, -69.600. The authored lens looks into the portal. This comparison faces the arena from nearby ground.
- **Probe-review.html** is a self-contained local contact sheet. Use Held and comparison to see the exceptions. **SHA256SUMS.txt** covers the candidate files.

The three separate probe ZIPs merge into mods/LUGraphics/probes/local under the game directory. Back up existing overrides first. Remove individual overrides and restart the game to use the baseline again. A local file takes precedence even when the base pack changes.

## Review decisions

| Section | Observation | Player candidate |
| --- | --- | --- |
| 1204 | The loading tunnel clears after warm-up. The original lens still sits in a bright portal effect. | Optional nearby override |
| 1900 | Scene 0 shows sky and isolated objects, including from other staging points. | Omitted |
| 1900.Scene16 | The floor is missing. Raising the lens six units did not recover it. | Omitted |
| 1900.Scene56 | Most of the cube is white, with exposed undersides. | Omitted |

The baker exports all selected valid files. These omissions apply to the reviewed baseline. Missing sections keep screen-space reflections where available. The runtime uses valid SSR hits first and GGX-filtered probes for misses. The front end has no probe.

## Evidence and limits

- 339 renderer tests and 18 baker tests passed. The renderer suite included the available client shaders. The job tests include interrupted work, stale files, invalid outputs, locked progress files and partial failure.
- The final player ZIP was extracted over a private vanilla test copy. With PBR and SSR enabled, its renderer log showed Red Blocks and Concert loaded, 1204 without a cube, and Red Blocks loaded again on return. The test copy contained a deliberately damaged Red Blocks override and a valid Concert override. This verifies selection and fallback. It does not measure every reflected pixel.
- The initial vanilla survey and initial Wonderland run attempted all 138 sections. Wonderland completed 134 in that run. The extracted standalone app subsequently completed 14 of 14 including all four previous failures. A repeat reported 14 current and zero pending. A world export produced seven Nimbus probes.
- The corrected vanilla bake used two disjoint world lists on isolated copies with separate loopback ports. Both finished without unresolved jobs, 59 and 79. The same renderer and source fingerprint were verified across the combined set. The final app recaptured 1204 with a discarded first sweep. Other sections were not all repeated with that timing change.
- The camera checks eye, orientation, projection, scene and environment stability. Validation covers dimensions, BC1 layout, six faces, eight mip levels and recorded hashes. Bright, dark and flat faces were flagged for inspection. Visual checks were selective. Native animation, material recognition and streamed scenery can still affect results. Byte-identical rebakes are not guaranteed.
- The standalone GUI preview and CLI were exercised from extracted ZIPs with development tools removed from PATH. A clean Windows machine without those tools was not available. Only recognized unpacked 1.10.64 clients were tested. Packed clients and arbitrary custom executable builds are unsupported.
- The release files are local only. See DISTRIBUTION.md for licensing and source obligations before considering any distribution.
