# Reports the newest GLIBC_ symbol version a Linux .so needs (objdump -T, GLIBC_ versions only) and lists the symbols above the limit.
# Over the limit: a warning and exit 0; with -Release an error and exit 1. A missing objdump (binutils) throws.
# Used by build.ps1 after each .so; also runnable by hand: pwsh check_glibc.ps1 -So <file> [-Limit 2.35] [-Release]
param([Parameter(Mandatory = $true)][string]$So, [string]$Label = '', [string]$Limit = '2.35', [switch]$Release)
$ErrorActionPreference = 'Stop'
if (-not (Get-Command objdump -ErrorAction SilentlyContinue)) { throw "objdump not found: install binutils (Debian/Ubuntu: apt install binutils; Fedora: dnf install binutils)" }
if (-not (Test-Path -LiteralPath $So)) { throw "check_glibc: no such file: $So" }
if (-not $Label) { $Label = Split-Path -Leaf $So }
$lines = @(& objdump -T -- $So 2>&1)
if ($LASTEXITCODE) { throw "objdump -T failed for ${So}: $($lines -join ' ')" }
$syms = @()
foreach ($l in $lines) {
    if ("$l" -match '\(?GLIBC_(\d+(?:\.\d+)+)\)?\s+(\S+)\s*$') { $syms += [pscustomobject]@{ ver = [version]$Matches[1]; sym = $Matches[2] } }
}
$lim = [version]$Limit
if (-not $syms.Count) { Write-Output "${Label}: no GLIBC_ symbols (limit $Limit) ok"; exit 0 }
$newest = ($syms | Sort-Object ver | Select-Object -Last 1).ver
$over = @($syms | Where-Object { $_.ver -gt $lim } | Sort-Object @{ e = 'ver'; d = $true }, sym)
if (-not $over.Count) { Write-Output "${Label}: newest glibc GLIBC_$newest (limit $Limit) ok"; exit 0 }
$msg = "${Label}: newest glibc GLIBC_$newest is over the limit $Limit; symbols over it:`n" + (($over | ForEach-Object { "  $($_.sym) (GLIBC_$($_.ver))" }) -join "`n")
if ($Release) { [Console]::Error.WriteLine("error: $msg"); exit 1 }
Write-Warning "$msg`n  (only a warning without -Release: the .so runs on this machine's glibc; a -Release build must stay within the limit)"
exit 0
