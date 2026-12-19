# LU Probe Baker delivery agreement

On 19 December 2026 Hollis approved the proposed baker and runtime scope. “I agree with all, including your recommendations” and “Let's defer PlayeraPosition unless we find it's truly justified.”

Ship separate local Windows release candidates. Players receive LU Graphics with a baseline pack. Authors receive a GUI and CLI with an isolated local server. The selected unpacked 1.10.64 client supplies assets. Support vanilla, Wonderland and compatible custom content. Packed clients are a stretch goal. The author tool should run without development tools, administrator access, an existing game server or a real account.

Keep the authored lens in probes.ini. Handle player staging internally. Automate all, world and individual selection, readiness checks, retries, restart and resume, progress, review, failure reporting and validated replacement. Exercise both client variants and attempt all 138 sections. Keep temporary game state separate from the source client.

Capture terrain, sky, native styling, foliage, buildings, static props, default smashables, emissive surfaces, authored local lights and ambient specular. Filter players, actors, vehicles, transient effects, character shadows, overlays, post-processing and reflection feedback. Target 128-square BC1 DDS cubemaps with GGX-prefiltered mips. Preserve raw color and adjust strength, roughness and hemisphere attenuation at runtime.

Use native environment transitions, scene overrides and SSR hit priority. Fall back to a baked probe on misses and preserve SSR without a probe. Keep character-only filtering and front-end exclusion. Retire ordinary runtime capture after validating the replacement.

Local builds, isolated runs, appropriate permissive dependencies, incremental local commits and release candidates are approved. Leave the normal client alone. Keep public distribution, pushes and third-party redistribution separate.
