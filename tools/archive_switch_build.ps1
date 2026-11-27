# burnout-nx (2026-11-26, the owner's request): keep a copy of every Switch NRO that is built, each with a README.
#   out\builds_archive\b<NNN>_<built yyyy-MM-dd_HHmm>_<kind>_<sha12>\burnout-nx.nro
#   out\builds_archive\b<NNN>_...\README.txt       build number, version, author, kind (everyday / guard / PGO),
#                                                   PGO and LTO, commit, changes since the last archived build, dates,
#                                                   SHA-256, notes
#   out\builds_archive\INDEX.txt                    one line per archived build, rewritten on every run
# out\ is ignored by git: the NROs hold the recompiled game code and stay on this PC (never commit or upload them).
# tools\build_switch.bat runs this after every successful build, and tools\stage_switch_latest.ps1 runs it with its
# -Status text. An NRO whose SHA-256 is already archived is not copied again; -Notes is then added to its README.
#   powershell -ExecutionPolicy Bypass -File tools\archive_switch_build.ps1 [-Build app\out\switch] [-Notes "text"]
#   back-filling an older NRO: -Nro <file> -Kind guard -Commit <hash, or none> -Notes "text"
# Set NO_ARCHIVE=1 in the environment to build without archiving.
param(
    [string]$Build = "app\out\switch",
    [string]$Nro = "",
    [string]$Kind = "",
    [string]$Commit = "auto",
    [string]$Notes = ""
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$archive = Join-Path $root "out\builds_archive"
$buildDir = if ([IO.Path]::IsPathRooted($Build)) { $Build } else { Join-Path $root $Build }
$buildDir = [IO.Path]::GetFullPath($buildDir)
if (-not $Nro) { $Nro = Join-Path $buildDir "renut.nro" }
if (-not (Test-Path -LiteralPath $Nro)) { throw "No NRO at $Nro" }
$item = Get-Item -LiteralPath $Nro
# .NET hashing, not Get-FileHash: Windows PowerShell started from pwsh 7 (its PSModulePath) cannot load that cmdlet.
function Get-Sha256([string]$p) {
    $f = [IO.File]::OpenRead($p)
    try { -join ([Security.Cryptography.SHA256]::Create().ComputeHash($f) | ForEach-Object { $_.ToString("X2") }) } finally { $f.Close() }
}
$sha = Get-Sha256 $Nro
$now = Get-Date
New-Item -ItemType Directory -Force $archive | Out-Null

function Write-Index {
    $lines = @("burnout-nx Switch builds kept on this PC (newest last). Each folder holds the NRO and a README.",
               "Rewritten by tools\archive_switch_build.ps1. Never commit or upload these files.", "")
    foreach ($d in Get-ChildItem -LiteralPath $archive -Directory -Filter "b???_*" | Sort-Object Name) {
        $r = Join-Path $d.FullName "README.txt"
        $s = if (Test-Path -LiteralPath $r) { (Select-String -LiteralPath $r -Pattern '^Summary: (.*)$' | Select-Object -First 1) } else { $null }
        $lines += "{0}  {1}" -f $d.Name, $(if ($s) { $s.Matches[0].Groups[1].Value } else { "" })
    }
    Set-Content -LiteralPath (Join-Path $archive "INDEX.txt") -Value $lines -Encoding utf8
}

# Already archived? Then only add the notes.
foreach ($d in Get-ChildItem -LiteralPath $archive -Directory -Filter "b???_*") {
    $r = Join-Path $d.FullName "README.txt"
    if ((Test-Path -LiteralPath $r) -and (Select-String -LiteralPath $r -Pattern "^SHA-256: $sha$" -Quiet)) {
        if ($Notes) {
            Add-Content -LiteralPath $r -Value ("Note added {0}: {1}" -f $now.ToString('yyyy-MM-dd HH:mm'), $Notes) -Encoding utf8
            Write-Output "Already archived as $($d.Name); note added."
        } else { Write-Output "Already archived as $($d.Name)." }
        Write-Index
        exit 0
    }
}

# The NRO's own title, author and version (its NACP, in the asset section after the NRO image).
$nacpName = ""; $nacpAuthor = ""; $nacpVersion = ""
try {
    $fs = [IO.File]::OpenRead($Nro)
    $br = New-Object IO.BinaryReader($fs)
    $fs.Position = 0x18; $size = $br.ReadUInt32()
    $fs.Position = $size
    if ([Text.Encoding]::ASCII.GetString($br.ReadBytes(4)) -eq "ASET") {
        $fs.Position = $size + 0x18; $nacpOff = $br.ReadUInt64(); $nacpSize = $br.ReadUInt64()
        if ($nacpSize -ge 0x3070) {
            $fs.Position = $size + $nacpOff; $nacp = $br.ReadBytes(0x3070)
            $str = { param($o, $n) [Text.Encoding]::UTF8.GetString($nacp, $o, $n).Split([char]0)[0] }
            $nacpName = & $str 0 0x200; $nacpAuthor = & $str 0x200 0x100; $nacpVersion = & $str 0x3060 0x10
        }
    }
    $fs.Close()
} catch { if ($fs) { $fs.Close() } }

# Build options from the folder's CMake cache (only when the NRO is that folder's own).
$opts = @{}
$cache = Join-Path $buildDir "CMakeCache.txt"
$fromFolder = ([IO.Path]::GetFullPath($Nro) -eq [IO.Path]::GetFullPath((Join-Path $buildDir "renut.nro")))
if ($fromFolder -and (Test-Path -LiteralPath $cache)) {
    foreach ($l in Get-Content -LiteralPath $cache) {
        if ($l -match '^(BANJO_PGO|BANJO_SWITCH_LTO|BANJO_RENUT_RELEASE_SHADERS|SASRT_HOT_GUARD_FORMS|SASRT_HOT_IN_PLACE|BURNOUT_RENUT_HOOKS|CMAKE_BUILD_TYPE|BANJO_PGO_DIR|BANJO_PGO_DIR_IN_PLACE):[A-Z]+=(.*)$') { $opts[$Matches[1]] = $Matches[2] }
    }
}
if (-not $Kind) {
    $Kind = switch ($opts["BANJO_PGO"]) { "generate" { "pgo-instrumented" } "use" { "pgo-release" } default {
        if ($opts["SASRT_HOT_GUARD_FORMS"] -eq "ON") { "guard" } else {
            switch -Regex ((Split-Path -Leaf $buildDir)) { 'pgo-gen' { "pgo-instrumented" } 'pgo-use' { "pgo-release" } 'guard' { "guard" } default { "everyday" } } } } }
}
$pgo = switch -Regex ($Kind) {
    'instrumented' { "INSTRUMENTED (BANJO_PGO=generate): collects a profile, slower than normal; not for play"; break }
    'release' {
        $dir = if ($opts["SASRT_HOT_IN_PLACE"] -eq "OFF") { $opts["BANJO_PGO_DIR"] } else { $opts["BANJO_PGO_DIR_IN_PLACE"] }
        $prof = if ($dir -and (Test-Path -LiteralPath $dir)) { Get-ChildItem -LiteralPath $dir -Recurse -File | Sort-Object LastWriteTime | Select-Object -Last 1 } else { $null }
        "YES, optimized with a profile (BANJO_PGO=use)" + $(if ($dir) { ", profile folder $dir" } else { "" }) + $(if ($prof) { ", newest profile file $($prof.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))" } else { "" }); break }
    default { if ($opts["BANJO_PGO"]) { "BANJO_PGO=$($opts['BANJO_PGO'])" } else { "no" } }
}

# Commit: HEAD now (the default, right after a build), a given hash, or "" for none known.
Push-Location $root
try {
    $dirty = @()
    if ($Commit -eq "auto") {
        $Commit = (git rev-parse --short=12 HEAD 2>$null)
        $dirty = @(git status --porcelain --untracked-files=no 2>$null)
        $branch = (git rev-parse --abbrev-ref HEAD 2>$null)
    } elseif ($Commit -and $Commit -ne "none") {
        $c = (& git rev-parse --short=12 "$Commit^{commit}" 2>&1 | Out-String).Trim()
        if ($LASTEXITCODE -ne 0) { throw "No commit $Commit in this repository" }
        $Commit = $c
        $branch = ""
    } else { $Commit = ""; $branch = "" }
    $commitLine = if ($Commit) { "$Commit" + $(if ($branch) { " (branch $branch)" } else { "" }) + " " + (git log -1 --format='%ad "%s"' --date=format:'%Y-%m-%d %H:%M' $Commit 2>$null) } else { "unknown (not recorded when this NRO was built)" }
    if ($dirty.Count) { $commitLine += "`r`n         plus $($dirty.Count) uncommitted change(s) in tracked files: " + (($dirty | Select-Object -First 15 | ForEach-Object { $_.Substring(3) }) -join ", ") }

    # Changes since the newest archived build that has a commit.
    $prev = $null
    foreach ($d in Get-ChildItem -LiteralPath $archive -Directory -Filter "b???_*" | Sort-Object Name -Descending) {
        $m = Select-String -LiteralPath (Join-Path $d.FullName "README.txt") -Pattern '^Commit:\s+([0-9a-f]{7,40})' -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($m) { $prev = @{ name = $d.Name; commit = $m.Matches[0].Groups[1].Value }; break }
    }
    $changes = @()
    if ($Commit -and $prev) {
        if ($prev.commit -eq $Commit) { $changes = @("  same commit as $($prev.name)" + $(if ($dirty.Count) { "; differs by the uncommitted changes above" } else { "" })) }
        else {
            $log = @(git log --no-merges --format='  %h %ad %s' --date=format:'%Y-%m-%d %H:%M' "$($prev.commit)..$Commit" 2>$null)
            $changes = @("  commits since $($prev.name) ($($prev.commit)):") + $(if ($log.Count) { $log | Select-Object -First 40 } else { @("  (none, or not an ancestor)") })
            if ($log.Count -gt 40) { $changes += "  ... and $($log.Count - 40) more" }
        }
    } elseif ($Commit) { $changes = @("  first archived build with a known commit") } else { $changes = @("  see the notes below") }
} finally { Pop-Location }

# Build number, folder, copy.
$last = Get-ChildItem -LiteralPath $archive -Directory -Filter "b???_*" | ForEach-Object { [int]$_.Name.Substring(1, 3) } | Sort-Object | Select-Object -Last 1
$num = if ($last) { $last + 1 } else { 1 }
$name = "b{0:D3}_{1}_{2}_{3}" -f $num, $item.LastWriteTime.ToString('yyyy-MM-dd_HHmm'), $Kind, $sha.Substring(0, 12)
$dest = Join-Path $archive $name
New-Item -ItemType Directory $dest | Out-Null
Copy-Item -LiteralPath $Nro -Destination (Join-Path $dest "burnout-nx.nro")
if ((Get-Sha256 (Join-Path $dest "burnout-nx.nro")) -ne $sha) { throw "Copy in $dest does not match the NRO" }

$version = if ($nacpVersion) { $nacpVersion } else { "unknown" }
$summary = "{0} {1} build {2}, {3}, built {4}, commit {5}" -f $(if ($nacpName) { $nacpName } else { "burnout-nx" }), $version, $num, $Kind, $item.LastWriteTime.ToString('yyyy-MM-dd HH:mm'), $(if ($Commit) { $Commit.Substring(0, 8) } else { "unknown" })
$optLines = @($opts.Keys | Where-Object { $_ -notlike "*_DIR*" } | Sort-Object | ForEach-Object { "  $_=$($opts[$_])" })
$readme = @(
    "Burnout Revenge Switch port (burnout-nx): archived build",
    "Summary: $summary",
    "",
    "Build number:  $num",
    "Version:       $version   (the NRO's own version string)",
    "Title:         $(if ($nacpName) { $nacpName } else { 'unknown' })",
    "Author:        $(if ($nacpAuthor) { $nacpAuthor } else { 'JediSolar' })",
    "Kind:          $Kind",
    "PGO:           $pgo",
    "LTO:           $(if ($opts['BANJO_SWITCH_LTO']) { $opts['BANJO_SWITCH_LTO'] } elseif ($Kind -like 'pgo*') { 'ON' } else { 'unknown' })",
    "Commit:        $commitLine",
    "Built:         $($item.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss zzz')) (the NRO's file time)",
    "Archived:      $($now.ToString('yyyy-MM-dd HH:mm:ss zzz'))",
    "Size:          $($item.Length) bytes ($([math]::Round($item.Length / 1MB, 1)) MB)",
    "SHA-256: $sha",
    "From:          $Nro",
    "",
    "Build options (CMake cache):",
    $(if ($optLines.Count) { $optLines } else { "  not recorded" }),
    "",
    "Changes:",
    $changes,
    "",
    "Notes:",
    $(if ($Notes) { "  $Notes" } else { "  (none given at build time)" }),
    "",
    "To play it: copy burnout-nx.nro to sdmc:/switch/burnout-nx/ on the SD card (rename the one there to *.bak first).",
    "Keep this file on this PC: it holds the recompiled game code. Never commit or upload it."
)
Set-Content -LiteralPath (Join-Path $dest "README.txt") -Value $readme -Encoding utf8
Write-Index
Write-Output "Archived $Nro as $name"
