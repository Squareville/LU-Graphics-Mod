# Local candidate contents

On 19 December 2026 Hollis approved “Produce local release candidates and probe packs.” These December 19 candidates were for local review. The December 20 Alpha 5 release covers only the player package and checksum. The author tools and server remain private.

The player archive contains the checked LU Graphics package, its notices, baseline DDS files and their manifest. It contains no server, client assets copied from disk, login helper, Python runtime or raw captures.

The author archive contains the app, a private CPython runtime and Tcl/Tk, Visual C++ runtime files, LU Graphics author DLLs and catalogs, the travel plugin, binary loader and version helpers, a loopback server, schema migrations and configuration templates. The game and its world resources come from the selected client. Temporary databases and account state stay in the working folder.

## Before any distribution

- Keep Lucurate source private. The creator's message shared by Hollis allowed builds. Review the separate helper binaries and SDK notices independently.
- The server checkout includes the GNU AGPL v3. Preserve its license. Prepare matching server source, the loopback overlay, the travel header and exact build instructions for review before distributing server binaries. Keep personal server configuration, databases and credentials out.
- Check redistribution and notice terms for the actual Windows runtimes, CPython and bundled extensions, Tcl/Tk, MariaDB libraries, zlib and server dependencies. Review rendered probe imagery and derived catalogs separately.
- The local candidate is not a corresponding-source distribution or a public release.
