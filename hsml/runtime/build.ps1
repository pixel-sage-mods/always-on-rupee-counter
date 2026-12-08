# Builds the Hyrule HUD Suite runtime (HSML) mod DLLs from mods.json: for each mod and variant, the site table
# (tools/gen_sites.py), then one DLL with clang from llvm-mingw (the compiler the recompilations' own builders ship).
# Output: out\<mod id>\<variant id>\<dll>. Development tool (needs Python for the generator); users get the DLLs.
param([string]$LlvmMingw = '', [string[]]$Only = @(), [string[]]$OnlyVariant = @(), [switch]$Diag, [string]$Config = '', [string]$OutRoot = '', [ValidateSet('', 'windows', 'linux')][string]$Target = '', [switch]$Release)   # -Config: another workspace's mods.json (cfg: paths are relative to it), its output under -OutRoot   # -Diag: out-diag\, with rt_diag.c (never released; builds on Linux too)   # -Target: windows (the .dll, default on Windows) or linux (the .so, default on Linux, gcc); on Linux/macOS hosts the DLL is cross-built with llvm-mingw   # -Release: a .so needing glibc newer than 2.35 fails the build (a warning otherwise; no effect on the Windows DLL)
$ErrorActionPreference = 'Stop'
$onWin = ($PSVersionTable.PSEdition -eq 'Desktop') -or [bool]$IsWindows   # Windows PowerShell 5.1 has no $IsWindows
function Wp([string]$s) { if ($onWin) { $s } else { $s.Replace('\', '/') } }   # the script's Windows-style path literals, as written on Windows, with / elsewhere
$sl = if ($onWin) { '\' } else { '/' }
if (-not $Target) { $Target = if ($onWin) { 'windows' } else { 'linux' } }
if ($Target -eq 'linux') {
    if ($onWin) { throw "-Target linux needs a Linux host (gcc builds the .so)" }
}
$rt = $PSScriptRoot
$src = Join-Path (Split-Path -Parent $rt) 'src'
# Toolchain: -LlvmMingw, else $env:HHS_LLVM_MINGW, else the newest llvm-mingw that Longshot's launcher downloaded
# (%LOCALAPPDATA%\LongshotLauncher\toolchains\<version>\LongshotBuilder\tools\llvm-mingw). [PixelSage staging: was machine-specific]
if (-not $LlvmMingw -and $env:HHS_LLVM_MINGW) { $LlvmMingw = $env:HHS_LLVM_MINGW }
if (-not $LlvmMingw -and $onWin -and $env:LOCALAPPDATA) {
    foreach ($d in @(Get-ChildItem -LiteralPath (Join-Path $env:LOCALAPPDATA 'LongshotLauncher\toolchains') -Directory -ErrorAction SilentlyContinue | Sort-Object Name -Descending)) {
        $c = Join-Path $d.FullName 'LongshotBuilder\tools\llvm-mingw'
        if (Test-Path -LiteralPath (Join-Path $c 'bin\x86_64-w64-mingw32-clang.exe')) { $LlvmMingw = $c; break }
    }
}
if ($Target -eq 'linux') {
    $cc = 'gcc'
    if (-not (Get-Command $cc -ErrorAction SilentlyContinue)) { throw "gcc not found: install it (Debian/Ubuntu: apt install gcc; Fedora: dnf install gcc)" }
    if (-not (Get-Command objdump -ErrorAction SilentlyContinue)) { throw "objdump not found: install binutils (Debian/Ubuntu: apt install binutils; Fedora: dnf install binutils)" }
    $py = if ($env:HHS_PYTHON) { $env:HHS_PYTHON } else { 'python3' }
    if (-not (Get-Command $py -ErrorAction SilentlyContinue)) { throw "python not found ($py): install Python 3.10+ (python3) or set HHS_PYTHON to an interpreter" }
} elseif ($onWin) {
    $cc = Join-Path $LlvmMingw 'bin\x86_64-w64-mingw32-clang.exe'
    if (-not (Test-Path -LiteralPath $cc)) { throw "llvm-mingw not found: pass -LlvmMingw <folder>" }
} else {
    $cc = if ($LlvmMingw) { Join-Path $LlvmMingw 'bin/x86_64-w64-mingw32-clang' } else { '' }
    if (-not $cc -or -not (Test-Path -LiteralPath $cc)) { throw "llvm-mingw (the clang cross-compiler for Windows DLLs) not found: pass -LlvmMingw <folder> or set HHS_LLVM_MINGW; get it from https://github.com/mstorsjo/llvm-mingw/releases (the ucrt x86_64 build for your host)" }
    $py = if ($env:HHS_PYTHON) { $env:HHS_PYTHON } else { 'python3' }
    if (-not (Get-Command $py -ErrorAction SilentlyContinue)) { throw "python not found ($py): install Python 3.10+ (python3) or set HHS_PYTHON to an interpreter" }
}
function Resolve-Rel([string]$p) {
    if ($p.StartsWith('src:')) { return Join-Path $src ($p.Substring(4) -replace '/', $sl) }
    if ($p.StartsWith('rt:')) { return Join-Path $rt ($p.Substring(3) -replace '/', $sl) }
    if ($p.StartsWith('cfg:') -and $Config) { return Join-Path (Split-Path -Parent (Resolve-Path -LiteralPath $Config).Path) ($p.Substring(4) -replace '/', $sl) }
    throw "path without src: or rt: $p"
}
$cfgFile = if ($Config) { (Resolve-Path -LiteralPath $Config).Path } else { Join-Path $rt 'mods.json' }
$cfg = Get-Content -Raw -LiteralPath $cfgFile | ConvertFrom-Json
$outBase = if ($OutRoot) { $OutRoot } else { $rt }
$zstd = @(Get-ChildItem -LiteralPath (Join-Path $rt (Wp 'third_party\zstd\lib\common')), (Join-Path $rt (Wp 'third_party\zstd\lib\decompress')) -Filter '*.c' | ForEach-Object FullName)
$results = @()
foreach ($m in $cfg.mods) {
    if ($Only.Count -and $Only -notcontains $m.id) { continue }
    foreach ($v in $m.variants) {
        if ($OnlyVariant.Count -and $OnlyVariant -notcontains $v.id) { continue }
        $out = Join-Path $outBase ((Wp "{0}\{1}\{2}") -f $(if ($Diag) { 'out-diag' } else { 'out' }), $m.id, $v.id)
        $gen = Join-Path $outBase ((Wp "gen\{0}_{1}_sites.c") -f $m.id, $v.id)
        New-Item -ItemType Directory -Force -Path $out | Out-Null
        $genArgs = @('-I', (Join-Path $rt (Wp 'tools\gen_sites.py')), '--sites') + @($m.sites | ForEach-Object { Resolve-Rel $_ }) +
                   @('--sources') + @($m.sources | Where-Object { $_.StartsWith('src:') -or $m.stub_all_sources } | ForEach-Object { Resolve-Rel $_ }) +
                   @('--name', $m.name, '--version', $m.version, '--variant', $v.label, '--out', $gen)
        if ($m.prepare) { $genArgs += @('--prepare', $m.prepare) }
        if ($env:HHS_PYTHON) { & $env:HHS_PYTHON @genArgs } elseif ($onWin) { & py -3 @genArgs } else { & python3 @genArgs }   # HHS_PYTHON: a Python 3.10+ interpreter (default: the py launcher)
        if ($LASTEXITCODE) { throw "site generation failed for $($m.id)/$($v.id)" }
        $inc = @('-I', (Join-Path $rt 'include')) + $(if ($v.include) { @('-I', (Resolve-Rel $v.include)) } else { @() }) + @($m.include | ForEach-Object { '-I'; Resolve-Rel $_ })
        $files = @($m.sources | ForEach-Object { Resolve-Rel $_ }) + @((Join-Path $rt 'hhs_rt.c'), $gen)
        if ($Diag) { $files += (Join-Path $rt 'rt_diag.c') }
        if ($m.zstd) { $files += $zstd }
        $dll = Join-Path $out $(if ($Target -eq 'linux') { $m.so } else { $m.dll })
        if ($Target -eq 'linux' -and -not $m.so) { throw "mods.json: mod $($m.id) has no so name (add it to mods.json)" }
        if ($Target -eq 'linux') {
            # gcc: the same -O2 -std=gnu11 and warnings; position-independent, one exported entry point (HsmlInit), no _FORTIFY_SOURCE or
            # stack protector (their *_chk / __stack_chk symbols would raise the glibc version), -z defs: every host symbol comes through HostSym
            $lin = Join-Path $outBase 'out/linux-include'   # a windows.h for src/ (it includes hos.h, whose Linux branch has the few Windows names src/ uses)
            New-Item -ItemType Directory -Force -Path $lin | Out-Null
            Set-Content -LiteralPath (Join-Path $lin 'windows.h') -Value '#include "hos.h"' -Encoding ascii
            $map = Join-Path $lin 'exports.map'   # the vendored zstd marks its API visible, so -fvisibility=hidden is not enough: only HsmlInit leaves the .so
            Set-Content -LiteralPath $map -Value '{ global: HsmlInit; local: *; };' -Encoding ascii
            $argv = @('-shared', '-fPIC', '-O2', '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
                      '-fvisibility=hidden', '-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=0', '-fno-stack-protector', '-DZSTD_DISABLE_ASM', '-DHHS_RUNTIME=1') + $(if ($Diag) { @('-DHHS_RT_DIAG=1') } else { @() }) +
                    @('-I', $lin) + $inc + $files + @('-o', $dll, '-Wl,-z,defs', "-Wl,--version-script=$map")
        } else {
        $argv = @('-shared', '-O2', '-std=gnu11', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
                  '-DWIN32_LEAN_AND_MEAN', '-D_CRT_SECURE_NO_WARNINGS', '-D_WIN32_WINNT=0x0A00', '-DZSTD_DISABLE_ASM', '-DHHS_RUNTIME=1') + $(if ($Diag) { @('-DHHS_RT_DIAG=1') } else { @() }) + $inc + $files +
                @('-o', $dll, '-static', '-Wl,--no-insert-timestamp', '-lbcrypt')
        }
        & $cc @argv
        if ($LASTEXITCODE) { throw "compile failed for $($m.id)/$($v.id)" }
        if ($Target -eq 'linux') {
            & (Join-Path $rt (Wp 'tools\check_glibc.ps1')) -So $dll -Label ("{0} ({1})" -f $m.so, $v.id) -Limit '2.35' -Release:$Release
            if ($LASTEXITCODE) { throw "glibc check failed for $($m.id)/$($v.id)" }
        }
        $hash = (Get-FileHash -LiteralPath $dll -Algorithm SHA256).Hash.ToLowerInvariant()
        $results += [pscustomobject]@{ mod = $m.id; variant = $v.id; dll = $dll; bytes = (Get-Item -LiteralPath $dll).Length; sha256 = $hash }
    }
}
$results | Format-Table -AutoSize | Out-String -Width 220 | Write-Output
if (-not $Diag) { $results | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outBase (Wp $(if ($Target -eq 'linux') { 'out\build-linux.json' } else { 'out\build.json' }))) -Encoding UTF8 }
