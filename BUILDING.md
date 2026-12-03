# Building Always-On Rupee Counter

Nothing in this repository is game data: each build reads the player's **own** dump of The Legend of Zelda: Ocarina of Time
(Switch 2, title 0400486024DEC000, update v131072, main Build ID E0F3CCFAF50065AE4EA01EB5AEB13B1A45DA3348).
Run `python tools/check_env.py` first.

## Configuration
| Variable | Used by | Meaning |
|---|---|---|
| `HHS_ANALYSIS` | Lichii build/tests | Folder with your decoded `text.bin` (main .text) and `PaNumDisplay_00.buil`. Default: `../.hud-analysis` next to the builder |
| `HHS_PYDEPS` | Lichii build/tests | Optional extra Python path holding `keystone`, `unicorn`. Default: `$HHS_ANALYSIS/deps`; or just `pip install -r lichii/requirements.txt` |
| `HHS_LLVM_MINGW` | HSML build | llvm-mingw root (contains `bin\x86_64-w64-mingw32-clang.exe`). Default: newest under `%LOCALAPPDATA%\LongshotLauncher\toolchains` |
| `HHS_PYTHON` | HSML build | Python for the site generator. Default: `py -3` |
| `HHS_PORT_EXES`, `HHS_MANAGER_APP` | `verify_port_symbols.ps1` only | Port exes to check, and the archived Manager PE reader it needs |

## Lichii edition
Requirements: Python 3.10+ and `pip install -r lichii/requirements.txt`; from your own dump, the decompressed `.text` segment of
`main` saved as `text.bin` and the layout `PaNumDisplay_00.buil` (from `UI/Layout2Archive/Common...blarc`). The builder checks
the `.text` fingerprint against `lichii/registry/memory_registry.json` and every hooked instruction, and refuses anything else.
```
cd lichii
python build.py --text <HHS_ANALYSIS>/text.bin --plate <HHS_ANALYSIS>/PaNumDisplay_00.buil --only rupee-current-only rupee-current-max --out ../build/lichii
python -m unittest discover -s tests -v
```
Output is deterministic: identical inputs give byte-identical ZIPs.

## HSML edition (Windows)
Requirements: Windows PowerShell 5.1, Python 3.10+, llvm-mingw (the one Longshot's launcher downloads works).
```
powershell -ExecutionPolicy Bypass -File hsml\runtime\build.ps1 -Only rupee -OutRoot build\hsml
powershell -ExecutionPolicy Bypass -File hsml\runtime\tools\make-package.ps1   # see its header for -Template/-Config
```
DLLs land in `build\hsml\out\<mod>\<variant>\`. The site tables are regenerated into `build\hsml\gen\`.

## HSML edition (Linux)
Requirements: PowerShell 7 (the build script is `pwsh`, not Windows PowerShell), gcc with libc headers, Python 3.10+ (`python3`),
binutils (`objdump`), and the ICU library PowerShell needs (`libicu`). Debian/Ubuntu (Ubuntu 22.04 shown): `sudo apt install gcc libc6-dev python3 binutils libicu70 curl`
(the ICU package name carries the release number, e.g. `libicu74` on Ubuntu 24.04); Fedora: `sudo dnf install gcc glibc-devel python3 binutils libicu curl`.
Installing PowerShell 7 itself needs no root (only the `apt`/`dnf` packages above do): this fetches Microsoft's prebuilt 7.7.0 tarball into your home folder and checks its SHA-256
(the same file and checksum CI uses; distro packages of PowerShell 7 work too, see Microsoft's install guide for `powershell`).
```
curl -fsSL -o /tmp/pwsh.tar.gz https://github.com/PowerShell/PowerShell/releases/download/v7.7.0/powershell-7.7.0-linux-x64.tar.gz
echo "c89d9c682d2c403dfe726f3df948e359675235a5bd6fab535776de69729ca0cb  /tmp/pwsh.tar.gz" | sha256sum -c -
mkdir -p ~/pwsh && tar -xzf /tmp/pwsh.tar.gz -C ~/pwsh && chmod +x ~/pwsh/pwsh
~/pwsh/pwsh -NoProfile -File hsml/runtime/build.ps1 -Release
```
Run the last line from the repository root. The `.so` files land in `hsml/runtime/out/rupee/<variant>/AlwaysOnRupee.so`
(`current-only` and `current-max`). Without `-Target` the script builds for the host, so on Linux it builds the `.so` with gcc.
`-Release` makes a `.so` that needs a glibc newer than 2.35 fail the build (without it, a warning), so the file loads on
current distributions. Build on Ubuntu 22.04 or another system with glibc 2.35 or older if you want a binary you can share.

The runtime shares a small block of memory between the suite's mods through `/dev/shm/HyruleHUDSuite-runtime-<pid>`. At start
it removes such segments only when their process no longer exists, checked with `kill(pid, 0)`. A game run inside a container
that shares `/dev/shm` with the host, under a different pid namespace, could therefore see a live segment as stale. That setup
isn't expected.

To build the Windows DLL from Linux, add `-Target windows` and point `-LlvmMingw` (or `HHS_LLVM_MINGW`) at a Linux llvm-mingw
(the ucrt x86_64 build for your host, from https://github.com/mstorsjo/llvm-mingw/releases; it contains
`bin/x86_64-w64-mingw32-clang`):
```
~/pwsh/pwsh -NoProfile -File hsml/runtime/build.ps1 -Target windows -LlvmMingw <llvm-mingw folder>
```
`hsml/runtime/tools/make-package.ps1 -Template rupee` then packs every binary present per variant (DLL, `.so`, or both) into the
package ZIPs in `hsml/runtime/dist/`. CI (`.github/workflows/build.yml`) does all of this on every push and publishes the ZIPs on a tag.

## Legacy native edition
`legacy-native/` is the retired rebuild-into-the-game installer. Reference only.

## The published Lichii edition (v1.0 Wallet Upgrade Colors)
It is built in two stages: first the v0.9 counter above, then `lichii/wallet-upgrade-colors/` (see its README):
```
cd lichii/wallet-upgrade-colors
python ../build.py --text <text.bin> --plate <PaNumDisplay_00.buil> --only rupee-current-only rupee-current-max --out "Hyrule HUD Suite/dist"
python build_wallet_v1.py --out out      # needs HHS_LLVM_MINGW (clang, ld.lld, llvm-objcopy); do not run with python -I
```
