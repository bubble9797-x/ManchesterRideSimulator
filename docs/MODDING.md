# Client mods and private maps

Create a mod bundle from a cooked content directory with:

```powershell
Tools\\mods\\build_mod.ps1 -Source .\\MyMod\\Content -Output .\\Mods\\MyMod.pak
```

Put the resulting `.pak` in the installed game's `Mods` folder. The game mounts
bundles at startup and reports them in **Mods & custom maps**. Client mods are
opt-in with `-AllowClientMods` (or `-Standalone`) and are never authoritative
content for the public multiplayer server.

Custom maps must live below `/Game/Mods/` in the bundle and can be opened with
the developer console command `MRMap Mods/YourMap`. Traversal and non-mod paths
are rejected. Use custom maps only in standalone or private/self-hosted sessions.
