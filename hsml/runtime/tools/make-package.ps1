# Makes the user-facing HSML package ZIPs from packages/<name>.json and the binaries build.ps1 made (the Windows DLL, the
# Linux .so, or both, per variant). Runs under PowerShell 7 on Linux and Windows. Development tool.
#
# One ZIP per variant, holding only what installs and runs, laid out exactly as it sits in the game's mods folder:
#     <folder>/hsml/<dll>, <so>      the runtime binaries present in the variant's output folder (DLL, .so, or both)
#     <folder>/hhs-package.json      small manifest the Manager validates (ids, platforms, requirements, SHA-256s)
#     <folder>/NOTICES.txt           license statement, credits and the third-party notices the DLL needs
#     <folder>/LICENSE.txt           only for packages whose license text must travel with the binary (GPL)
# No source, build scripts or tests. When the template sets "source_archive" (GPL packages), the version-matched
# corresponding source goes into a separate "<name> v<version> (HSML) - Source.zip" next to the binary ZIPs, and the
# manifest and NOTICES.txt name it. The development source itself stays in the workspace.
param([Parameter(Mandatory = $true)][string]$Template, [string]$OutDir = '', [string]$Config = '', [string]$OutRoot = '')   # -Config: another workspace's mods.json (its packages\<Template>.json and cfg: paths beside it)
$ErrorActionPreference = 'Stop'
$rt = Split-Path -Parent $PSScriptRoot
$src = Join-Path (Split-Path -Parent $rt) 'src'
if (-not $OutDir) { $OutDir = Join-Path $(if ($Config) { Split-Path -Parent (Resolve-Path -LiteralPath $Config).Path } else { $rt }) 'dist' }
$cfgDir = if ($Config) { Split-Path -Parent (Resolve-Path -LiteralPath $Config).Path } else { $rt }
$outBase = if ($OutRoot) { $OutRoot } elseif ($Config) { $cfgDir } else { $rt }
$tpl = Get-Content -Raw -LiteralPath (Join-Path $cfgDir "packages/$Template.json") | ConvertFrom-Json
$cfg = @((Get-Content -Raw -LiteralPath (Join-Path $cfgDir 'mods.json') | ConvertFrom-Json).mods | Where-Object id -eq $tpl.build)[0]
if (-not $cfg) { throw "mods.json has no build $($tpl.build)" }
function Resolve-Rel([string]$p) {
    if ($p.StartsWith('src:')) { return Join-Path $src ($p.Substring(4) -replace '\\', '/') }
    if ($p.StartsWith('rt:')) { return Join-Path $rt ($p.Substring(3) -replace '\\', '/') }
    if ($p.StartsWith('cfg:')) { return Join-Path $cfgDir ($p.Substring(4) -replace '\\', '/') }
    throw "bad path $p"
}
function Sha([string]$f) { return (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash.ToLowerInvariant() }
$utf8 = [Text.UTF8Encoding]::new($false)
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function Write-Zip([string]$stage, [string]$zip) {
    # (entries named with '/' as the ZIP format wants: .NET Framework's CreateFromDirectory writes '\'; fixed times so a
    # rebuild of the same files gives the same ZIP)
    if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force }
    $fs = [IO.File]::Open($zip, [IO.FileMode]::CreateNew)
    try {
        $za = [IO.Compression.ZipArchive]::new($fs, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($f in @(Get-ChildItem -LiteralPath $stage -Recurse -File -Force | Sort-Object FullName)) {
                $e = $za.CreateEntry($f.FullName.Substring($stage.Length + 1).Replace('\', '/'), [IO.Compression.CompressionLevel]::Optimal)
                $e.LastWriteTime = [DateTimeOffset]::new(2026, 11, 21, 0, 0, 0, [TimeSpan]::Zero)
                $in = [IO.File]::OpenRead($f.FullName); $out = $e.Open()
                try { $in.CopyTo($out) } finally { $out.Dispose(); $in.Dispose() }
            }
        } finally { $za.Dispose() }
    } finally { $fs.Dispose() }
    Write-Output ("{0}  {1} bytes  sha256 {2}" -f $zip, (Get-Item -LiteralPath $zip).Length, (Sha $zip))
}

$m = $tpl.package
$folder = [string]$m.runtime.folder
$dv = if ($tpl.display_version) { [string]$tpl.display_version } else { [string]$m.version }
$variants = @($m.runtime.variants)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$work = Join-Path ([IO.Path]::GetTempPath()) ('hhs-pkg-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
try {
    # requirements: every hooked guest function (the site tables) and the port symbols hhs_rt.c resolves
    # (call-site sites: both functions must exist, neither is hooked through HSML; the exact call count is a requirement)
    $guest = @(); $hookable = @(); $callSites = @()
    foreach ($s in $cfg.sites) {
        foreach ($site in (Get-Content -Raw -LiteralPath (Resolve-Rel $s) | ConvertFrom-Json).sites) {
            if ($site.kind -eq 'callsite') {
                $cg = 0x80020000L + [Convert]::ToInt64($site.function, 16); $ce = 0x80020000L + [Convert]::ToInt64($site.callee, 16)
                $guest += $cg, $ce
                $callSites += [ordered]@{ caller = ('0x{0:x}' -f $cg); callee = ('0x{0:x}' -f $ce); count = [int]$site.count }
                continue
            }
            $g = if ($site.kind -eq 'call') { if ($site.callee) { [Convert]::ToInt64($site.callee, 16) } else { 0x80020000L + [Convert]::ToInt64($site.target, 16) } }
                 else { 0x80020000L + [Convert]::ToInt64($site.function, 16) }
            $guest += $g; $hookable += $g
        }
    }
    $guest = @($guest | Sort-Object -Unique | ForEach-Object { '0x{0:x}' -f $_ })
    $hookable = @($hookable | Sort-Object -Unique | ForEach-Object { '0x{0:x}' -f $_ })
    # (a template's extra shape checks, e.g. the one call a callee-hooked guard expects in its function)
    foreach ($x in @($tpl.requires_extra.call_sites | Where-Object { $_ })) { $callSites += [ordered]@{ caller = [string]$x.caller; callee = [string]$x.callee; count = [int]$x.count } }
    $callSites = @($callSites | Sort-Object { $_.caller + $_.callee } -Unique)
    $hostSyms = @('a64_lookup', 'hos_sys_alloc', 'hos_log', 'hos_now_ns', 'hos_mark_written', 'hos_present_count') + @($cfg.host_symbols | Where-Object { $_ })

    # ---- the separate source archive (GPL packages): the corresponding source of every variant's binaries ----------------
    $sourceRef = $null
    if ($tpl.source_archive) {
        $srcName = "{0} v{1} (HSML) - Source" -f $m.name, $dv
        $srcStage = Join-Path $work 'source'; $srcDir = Join-Path $srcStage $srcName
        $copy = @($cfg.sources) + @($cfg.sites) + @($cfg.include) + @($cfg.variants | ForEach-Object include)
        $copy += @('rt:hhs_rt.c', 'rt:include', 'rt:build.ps1', 'rt:mods.json', 'rt:tools/gen_sites.py', 'rt:tools/make-package.ps1', "rt:packages/$Template.json", 'rt:third_party/hsml')
        if ($cfg.zstd) { $copy += 'rt:third_party/zstd' }
        # the Linux build's pieces (when this repo has them): the SHA-256 for the .so, the glibc checker, the load test
        foreach ($x in @('sha256_linux.c', 'tools/check_glibc.ps1', 'tests')) { if (Test-Path -LiteralPath (Join-Path $rt $x)) { $copy += "rt:$x" } }
        $copy += @($tpl.source_extra | Where-Object { $_ })
        foreach ($p in ($copy | Where-Object { $_ } | Sort-Object -Unique)) {
            $from = Resolve-Rel $p
            $sub = if ($p.StartsWith('src:')) { 'native/src/' + $p.Substring(4) } else { 'native/runtime/' + $p.Substring(3) }
            $to = Join-Path $srcDir $sub
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
            if (Test-Path -LiteralPath $from -PathType Container) { Copy-Item -LiteralPath $from -Destination $to -Recurse -Force } else { Copy-Item -LiteralPath $from -Destination $to -Force }
        }
        foreach ($g in @(Get-ChildItem -LiteralPath (Join-Path $rt 'gen') -Filter "$($cfg.id)_*_sites.c")) {
            $to = Join-Path $srcDir 'native/runtime/gen'; New-Item -ItemType Directory -Force -Path $to | Out-Null; Copy-Item -LiteralPath $g.FullName -Destination $to
        }
        # the repository's CI workflows, beside the hsml folder (when present)
        $wf = Join-Path (Split-Path -Parent (Split-Path -Parent $rt)) '.github'
        if (Test-Path -LiteralPath $wf -PathType Container) { Copy-Item -LiteralPath $wf -Destination (Join-Path $srcDir '.github') -Recurse -Force }
        Get-ChildItem -LiteralPath $srcDir -Recurse -Filter '__pycache__' -Directory | Remove-Item -Recurse -Force
        if ($tpl.license_file) { Copy-Item -LiteralPath (Resolve-Rel $tpl.license_file) -Destination (Join-Path $srcDir 'LICENSE.txt') }
        [IO.File]::WriteAllText((Join-Path $srcDir 'README.txt'), (@(
            "$($m.name) $dv (HSML edition) - corresponding source",
            '',
            "This is the complete source of the binaries (DLL and .so) in the $($m.name) v$dv (HSML) ZIPs ($(@($variants | ForEach-Object label) -join ', ')).",
            'Build: native/runtime/build.ps1 with PowerShell 7 (-Target windows: llvm-mingw clang; -Target linux: gcc; Python for',
            'tools/gen_sites.py); the variant is chosen by its include folder in native/runtime/mods.json. See LICENSE.txt and the notices in each file.') + @($tpl.source_readme | Where-Object { $_ }) -join "`r`n") + "`r`n", $utf8)
        $srcZip = Join-Path $OutDir "$srcName.zip"
        Write-Zip $srcStage $srcZip
        $sourceRef = [ordered]@{ archive = "$srcName.zip"; sha256 = (Sha $srcZip); note = 'Published next to this package''s download.' }
        if ($tpl.source_url) { $sourceRef.url = [string]$tpl.source_url }
    }

    # ---- one install ZIP per variant ----------------------------------------------------------------------------------
    foreach ($v in $variants) {
        # every binary present in the variant's output folder goes in: the Windows DLL, the Linux .so, or both
        $vout = Join-Path $outBase ("out/{0}/{1}" -f $cfg.id, $v.id)
        $names = @(@($cfg.dll, $cfg.so) | Where-Object { $_ })
        $present = @($names | Where-Object { Test-Path -LiteralPath (Join-Path $vout $_) })
        if (-not $present.Count) { throw "not built: none of $($names -join ', ') in $vout (run build.ps1)" }
        $stage = Join-Path $work ("pkg-" + $v.id); $dir = Join-Path $stage $folder
        New-Item -ItemType Directory -Force -Path (Join-Path $dir 'hsml') | Out-Null
        foreach ($b in $present) { Copy-Item -LiteralPath (Join-Path $vout $b) -Destination (Join-Path $dir "hsml/$b") }
        # the edition's RomFS files (mods.json variant "romfs"), installed as <folder>\romfs\ for the port's own loader
        $cv = @($cfg.variants | Where-Object id -eq $v.id)[0]
        $romfs = @()
        if ($cv -and $cv.romfs) {
            $rsrc = Resolve-Rel ([string]$cv.romfs)
            Copy-Item -LiteralPath $rsrc -Destination (Join-Path $dir 'romfs') -Recurse
            foreach ($rf in @(Get-ChildItem -LiteralPath (Join-Path $dir 'romfs') -Recurse -File | Sort-Object FullName)) {
                $rrel = $rf.FullName.Substring($dir.Length + 1).Replace('\', '/')
                $romfs += [ordered]@{ from = $rrel; to = $rrel; sha256 = (Sha $rf.FullName) }
            }
        }
        $licFiles = @($m.license.files)
        if ($tpl.license_file) { Copy-Item -LiteralPath (Resolve-Rel $tpl.license_file) -Destination (Join-Path $dir 'LICENSE.txt') }
        $edition = if ($variants.Count -gt 1) { if ($tpl.edition_format) { [string]$tpl.edition_format -f $v.label } else { " - $($v.label)" } } else { '' }
        $n = @("$($m.name) $dv$edition (HSML edition)", ('=' * 72), '') + @($tpl.license_statement) + @('')
        if ($sourceRef) {
            $n += @('Source: the complete corresponding source of these binaries is the separate archive', "    $($sourceRef.archive)  (SHA-256 $($sourceRef.sha256))",
                    'published next to this download' + $(if ($sourceRef.url) { " at $($sourceRef.url)" } else { '' }) + '.', '')
        }
        $n += @('Credits') + @($m.credits | ForEach-Object { "  - $($_.name): $($_.role)" }) + @('')
        $i = 0
        foreach ($tp in @($tpl.third_party)) {
            $i++
            $n += @(('-' * 72), "Third-party notice $i. $($tp.name) - $($tp.license)", '', $tp.notice, '')
            if ($tp.notice_file) { $n += @((Get-Content -Raw -LiteralPath (Resolve-Rel $tp.notice_file)).TrimEnd(), '') }
        }
        [IO.File]::WriteAllText((Join-Path $dir 'NOTICES.txt'), (($n -join "`r`n") + "`r`n"), $utf8)

        $man = [ordered]@{}
        foreach ($p in $m.PSObject.Properties) { if ($p.Name -notin @('runtime', 'source', 'third_party')) { $man[$p.Name] = $p.Value } }
        # (per edition: only what was verified with that edition's DLL)
        if ($man.compatibility) { $man.compatibility = [ordered]@{ verified = @($v.verified | Where-Object { $_ }); notes = [string]$m.compatibility.notes } }
        $man.third_party = @($tpl.third_party | ForEach-Object { [ordered]@{ name = $_.name; license = $_.license; files = @('NOTICES.txt') } })
        if ($sourceRef) { $man.source = $sourceRef }
        $requires = $(if ($callSites.Count) { [ordered]@{ guest_functions = $guest; hookable = $hookable; host_symbols = $hostSyms; call_sites = $callSites } } else { [ordered]@{ guest_functions = $guest; hookable = $hookable; host_symbols = $hostSyms } })
        # one build entry per binary present: the DLL as before, the .so beside it (same requirements: same hooks and symbols)
        $builds = @()
        foreach ($b in $present) {
            $rel = "hsml/$b"
            $isSo = ($b -eq $cfg.so)
            $builds += [ordered]@{ id = $(if ($isSo) { 'x64-linux' } else { 'x64' })
                                   platforms = @(if ($isSo) { 'triforce' } else { $m.runtime.platforms })
                                   platforms_untested = @(if ($isSo) { if (@($v.verified | Where-Object { $_ -and $_.platform -eq 'triforce' }).Count) { } else { 'triforce' } } else { $m.runtime.platforms_untested | Where-Object { $_ } })
                                   files = @(@([ordered]@{ from = $rel; to = $rel; sha256 = (Sha (Join-Path $dir $rel)) }) + $romfs)
                                   requires = $requires }
        }
        $man.runtime = [ordered]@{
            loader = $m.runtime.loader; hsml_api = $m.runtime.hsml_api; hsml_min = $m.runtime.hsml_min; folder = $folder
            variant = [ordered]@{ id = $v.id; label = $v.label }
            builds = $builds
        }
        [IO.File]::WriteAllText((Join-Path $dir 'hhs-package.json'), ($man | ConvertTo-Json -Depth 20), $utf8)
        Write-Zip $stage (Join-Path $OutDir ("{0} v{1}{2} (HSML).zip" -f $m.name, $dv, $edition))
    }
} finally { Remove-Item -LiteralPath $work -Recurse -Force }
