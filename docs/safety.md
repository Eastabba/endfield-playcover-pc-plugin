# Runtime safety rules

- Launch Endfield from the PlayCover App Library. Do not use `open` to launch it.
- Do not redirect command output into the game app, its container, or any VFS directory.
- Put extraction, probing, temporary banks and runtime snapshots in the workspace or an isolated `/tmp/ufr-*` directory.
- Before changing a game-container file, record size, SHA-256 and hard-link count; write a validated replacement to a temporary file and atomically rename it.
- Keep SSR, PC external textures and native Catalyst surface rebuilds in isolated experiments until matching scene-lifecycle and GPU evidence exists.
