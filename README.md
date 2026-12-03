# Always-On Rupee Counter

## Community development

**Open Source — Community Ports Welcome — Reduced Active Maintenance**

These are the existing PixelSage releases, preserved for the community; this publication is not a new gameplay update.
The currently published Lichii and Longshot packages are our final actively maintained release line for now.
Community forks, modifications, improvements and recompilation ports are welcome under each file's applicable source license.
Keep copyright, license and third-party notices intact. Credit and links to PixelSage are appreciated, not extra license conditions.
Unofficial ports are maintained independently by their authors. PixelSage does not commit to future recompilation or HSML
compatibility, regular pull-request review, or ongoing support for upstream updates.

> **Released.** Downloads: https://gamebanana.com/mods/737829 · Source · License: MIT + GPL-3.0-or-later parts (see `NOTICE.md`).

Keeps your Rupee total on screen during gameplay. **Current Only** or **Current & Max**. The published Lichii edition (v1.0 Wallet Upgrade Colors) colours the icon by wallet size: 200 green, 500 blue, 1,000 red.

## Platforms
| Platform | Implementation | Release status |
|---|---|---|
| Lichii (Switch 2 emulator, build 177) | AArch64 `subsdk` module + IPS32 patch (`lichii/`) | existing release; reduced maintenance |
| Longshot (PC recompilation) via the HSML loader | Windows DLL loaded by HSML (`hsml/`) | existing release; reduced maintenance |
| Hookshot | same HSML DLL (played during development) | no |
| Triforce (Linux) via HSML's native Linux loader | native `.so` loaded by HSML (`hsml/`, built by CI; see `BUILDING.md`) | version 1.3, not yet published |
| ReLink, other ports | community ports welcome — see `docs/PORTING.md` | no |

## Repository layout
```
lichii/            Lichii edition: build.py, validate.py, hhs/ (build library), registry/, src/<mod>/ (AArch64 assembly), readme/, tests/
hsml/
  runtime/         HSML adapter (hhs_rt.c, include/hos.h), build.ps1, tools/ (gen_sites.py, make-package.ps1), gen/, packages/, third_party/
  src/core/        shared gameplay helpers (C)        src/mods/<mod>/   the mod's gameplay C, site tables, variant configs
  tools/           geometry generators
legacy-native/     retired native (rebuild) edition installer, kept for reference
docs/              ARCHITECTURE, HOOKS, PORTING, SOURCE_STATUS
tools/check_env.py environment check
```

## License
**MIT** for the Lichii edition, the mod code, tools and docs; **GPL-3.0-or-later** for `hsml/src/core/longshot/host/hhs_core.c`, `hsml/runtime/include/hos.h` and `legacy-native/longshot-patch-GPL-3.0/` — so the **HSML DLLs are GPL-3.0-or-later**. Third-party folders keep their licenses. Details: `NOTICE.md`.
Credit: please mention "Based on … by PixelSage" and link the GameBanana page and this repository (a request, not a license condition — see `CONTRIBUTING.md`).

## Building at a glance
| Need | Version used for the published files | Notes |
|---|---|---|
| Python | 3.13 (3.10+ works) | `pip install keystone-engine==0.9.2 unicorn zstandard Pillow` (`lichii/requirements.txt`) |
| llvm-mingw (clang + LLD) | 23.1.5 (the one Longshot 3.0.0's launcher installs) | other versions build working but not byte-identical binaries |
| Windows PowerShell or PowerShell 7 | 5.1 / 7 (7 required on Linux) | HSML build scripts |
| HSML | 1.3.0 / 2.0.0 (Windows); 2.1+ (Linux) | only to *run* the HSML edition (https://gamebanana.com/mods/741559) |

**Game-derived inputs you must provide yourself (never included, never commit them):** from your own legally obtained dump of
*The Legend of Zelda: Ocarina of Time* (Switch 2, title 0400486024DEC000, update v131072, main Build ID E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348):
- `text.bin` — the decompressed `.text` segment of `main`
- `PaNumDisplay_00.buil` — the HUD number-plate layout
Put them in one folder and point `HHS_ANALYSIS` at it. The builders verify the `.text` fingerprint and every hooked instruction and refuse anything else.

```powershell
$env:HHS_ANALYSIS   = "<folder with your game-derived inputs>"
$env:HHS_LLVM_MINGW = "<llvm-mingw root>"          # optional if Longshot's launcher installed one
python tools/check_env.py                          # checks everything below
cd lichii\wallet-upgrade-colors                 # the published Lichii edition (v1.0 Wallet Upgrade Colors), two stages:
python ..\build.py --text $env:HHS_ANALYSIS\text.bin --plate $env:HHS_ANALYSIS\PaNumDisplay_00.buil --only rupee-current-only rupee-current-max --out "Hyrule HUD Suite\dist"
python build_wallet_v1.py --out out
cd ..\..
powershell -ExecutionPolicy Bypass -File hsml\runtime\build.ps1 -Only rupee -OutRoot build\hsml   # AlwaysOnRupee.dll per variant
```
Expected results and which published file each build reproduces byte-for-byte: `docs/SOURCE_STATUS.md`. Full details: `BUILDING.md`.

## Documentation
- `docs/ARCHITECTURE.md` — how the mod works on each platform, shared vs independent components
- `docs/HOOKS.md` — every game address the mod touches
- `docs/PORTING.md` — adapting it to another recompilation
- `docs/SOURCE_STATUS.md` — which source builds which published file, and what has been verified
- `BUILDING.md`, `INSTALL.md`, `RELEASES.md`, `KNOWN_ISSUES.md`, `CREDITS.md`, `CONTRIBUTING.md`

No game files, decoded executables, other authors' mods or saves are included. Every build reads your own game dump.
