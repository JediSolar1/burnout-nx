# burnout-nx (2026-11-25, adapted from katamari-nx's): a local Switch package of one build, for the owner's own SD card
# and for console profiles. Written under out\packages (ignored by git): never commit, upload or attach it, as the NRO
# holds the recompiled game code.
#   out\packages\<date>_<time>_<name>\
#     COPY_TO_SD_switch_burnout-nx\   burnout-nx.nro, renut.toml, configs\ (renut.toml, renut_play.toml, renut_ab.toml),
#                                     deko3d_shaders.bin when a prebuilt DKSH cache exists, game_root\ (your game files)
#     burnout-nx.elf                  the unstripped ELF of this NRO (console profiles map to it)
#     source_<commit>.tgz             git archive of HEAD (no game data, no generated code)
#     BUILD_MANIFEST.txt              build folder, its key options, SHA-256 of the NRO and ELF, the commit and whether
#                                     the working tree had uncommitted changes
#     README.txt, PACKAGE_NOTES.txt
# -GameRoot copies your extracted disc into game_root (about 3.8 GB).
#   powershell -File tools\package_switch.ps1 -Name test1 [-Build app\out\switch] [-Notes <file>] [-GameRoot <folder>]
param([string]$Name = "package", [string]$Build = "app\out\switch", [string]$Notes = "", [string]$GameRoot = "")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$drive = Get-PSDrive -Name ([IO.Path]::GetPathRoot($root).Substring(0, 1))
if ($drive.Free / 1GB -lt 2) { throw ("{0}: has {1:N1} GB free: not packaging" -f $drive.Name, ($drive.Free / 1GB)) }
$b = Join-Path $root $Build
$nro = Join-Path $b "renut.nro"
$elf = Join-Path $b "renut"
if (-not (Test-Path -LiteralPath $nro)) { throw "no NRO at $nro" }
if ($Name -notmatch '^[A-Za-z0-9][A-Za-z0-9_.-]*$') { throw "Use a simple package name." }
$stamp = Get-Date -Format "yyyy-MM-dd_HHmm"
$out = Join-Path $root "out\packages\${stamp}_$Name"
if (Test-Path -LiteralPath $out) { throw "$out exists" }
$sd = Join-Path $out "COPY_TO_SD_switch_burnout-nx"
New-Item -ItemType Directory -Force $sd, (Join-Path $sd "configs"), (Join-Path $sd "game_root") | Out-Null
Copy-Item -LiteralPath $nro (Join-Path $sd "burnout-nx.nro")
$dist = Join-Path $root "dist\switch\burnout-nx"
Copy-Item (Join-Path $dist "renut.toml") (Join-Path $sd "renut.toml")
Copy-Item (Join-Path $dist "*.toml") (Join-Path $sd "configs")
$cache = Join-Path $root "out\deko3d_shaders\deko3d_shaders.bin"
if (Test-Path -LiteralPath $cache) { Copy-Item -LiteralPath $cache $sd }
if ($GameRoot) {
    if (-not (Test-Path -LiteralPath (Join-Path $GameRoot "default.xex"))) { throw "no default.xex in $GameRoot" }
    $need = ((Get-ChildItem -LiteralPath $GameRoot -Recurse -File | Measure-Object -Sum Length).Sum + 1GB) / 1GB
    if ($drive.Free / 1GB -lt $need) { throw ("too little space for the game files ({0:N1} GB needed)" -f $need) }
    & robocopy $GameRoot (Join-Path $sd "game_root") /E /XJ /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "robocopy of the game files failed ($LASTEXITCODE)" }
} else {
    Set-Content -Path (Join-Path $sd "game_root\PUT_YOUR_GAME_FILES_HERE.txt") -Encoding ascii -Value `
        "Extract your own Burnout Revenge disc (Xbox 360, title 454107DC, executable 0.0.0.4) here: default.xex, data, fe, tracks and the rest."
}
if (Test-Path -LiteralPath $elf) { Copy-Item -LiteralPath $elf (Join-Path $out "burnout-nx.elf") }
Copy-Item (Join-Path $root "dist\switch\README.txt") $out
if ($Notes) { Copy-Item -LiteralPath $Notes (Join-Path $out "PACKAGE_NOTES.txt") }
Push-Location $root
try {
    $sha = (& git rev-parse --short=12 HEAD).Trim()
    $dirty = [bool](& git status --porcelain --untracked-files=no)
    & git archive --format=tar.gz -o (Join-Path $out "source_$sha.tgz") HEAD
} finally { Pop-Location }
$cacheFile = Join-Path $b "CMakeCache.txt"
$options = Select-String -LiteralPath $cacheFile -Pattern '^(BURNOUT_RENUT_HOOKS|BANJO_RENUT_RENDERER|SASRT_HOT_GUARD_FORMS|SASRT_HOT_IN_PLACE|BLUR_FPCR_ONE_MODE|REXGLUE_SWITCH_NVK|PLUME_SWITCH_NVK_LINK|BANJO_PGO|BANJO_SWITCH_LTO|CMAKE_BUILD_TYPE)[:=]' |
    ForEach-Object { "  " + $_.Line }
$manifest = @(
    "burnout-nx package $stamp ($Name)",
    "build folder: $Build",
    "NRO SHA-256: $((Get-FileHash -LiteralPath (Join-Path $sd 'burnout-nx.nro')).Hash)",
    "ELF SHA-256: $(if (Test-Path -LiteralPath (Join-Path $out 'burnout-nx.elf')) { (Get-FileHash -LiteralPath (Join-Path $out 'burnout-nx.elf')).Hash } else { 'none' })",
    "commit: $sha$(if ($dirty) { ' (the working tree had uncommitted changes: the source archive is the commit, not the build)' })",
    "options:"
) + $options
Set-Content -Path (Join-Path $out "BUILD_MANIFEST.txt") -Value $manifest -Encoding utf8
Write-Output "package: $out"
Get-Content (Join-Path $out "BUILD_MANIFEST.txt")
