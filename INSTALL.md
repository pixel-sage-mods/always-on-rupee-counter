# Installing Always-On Rupee Counter (no installer needed)

Download from GameBanana (see `RELEASES.md`). Install **one** variant per mod.

## Lichii
1. Close the game. 2. In Lichii right-click *The Legend of Zelda: Ocarina of Time* → **Properties → Add-Ons → Import Mod from ZIP**.
3. Choose the downloaded ZIP (it contains `0400486024DEC000/<mod folder>/exefs/...`). 4. Make sure it is ticked; untick older
versions and mods that use the same `subsdk` slot. 5. Start the game.

**Uninstall:** Properties → Add-Ons → untick or remove the add-on.

## Longshot (HSML)
1. Close Longshot. 2. Install the official HSML loader once — https://gamebanana.com/mods/741559 — by extracting it into the
folder that holds `bin\` and `longshot.exe`. 3. Extract this mod's ZIP and copy its `Always-On Rupee Counter` folder into `<Longshot>\mods\`
(→ `mods\Always-On Rupee Counter\hsml\*.dll`). 4. Start the game; `hsml.log` lists the mod as loaded.

**Uninstall:** delete `mods\Always-On Rupee Counter\` (or rename it to start with `_`). Do **not** remove HSML to uninstall one mod.

## Linux (Triforce, HSML)
1. Close the game. 2. Install HSML's native Linux loader (HSML 2.1 or newer) once, following its own Linux steps (https://github.com/ClaudioSchmidt/hsml):
extract its Linux zip into the port's folder, the one holding `bin/`. 3. Extract this mod's ZIP and copy its `Always-On Rupee Counter` folder into the game's
`mods/` folder (→ `mods/Always-On Rupee Counter/hsml/AlwaysOnRupee.so`). The same ZIP also holds the Windows DLL; the loader picks the `.so`.
4. Start the game the way HSML's Linux steps say: `sh hsml/hsml-start.sh` (HSML is injected by `LD_PRELOAD` through that script;
the game does not load it by itself). `hsml.log` in the game folder lists the mod as loaded.
Until it's fixed in HSML (a fix is pending there), the suite's HUD stacking does not work between a `.so` mod and a suite mod still loaded as a DLL (for example
this counter would draw behind HUD of Time's clock): install the suite's mods as `.so` builds together where they exist.

**Uninstall:** delete `mods/Always-On Rupee Counter/` (or rename it to start with `_`). Do **not** remove HSML to uninstall one mod.
