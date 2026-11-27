# burnout-nx (2026-11-22, the owner's request): the latest Switch build laid out for the SD card, in one folder a
# shortcut in the work folder points at:
#   out\switch_latest\switch\burnout-nx\burnout-nx.nro   the newest renut.nro of -Build (default app\out\switch)
#   out\switch_latest\switch\burnout-nx\renut.toml       the player settings (app\burnout_switch.toml)
#   out\switch_latest\switch\burnout-nx\game_root        a junction to the extracted game folder (..\game): Explorer
#                                                        copies its contents when the folder is copied to the card
#   out\switch_latest\BUILD_INFO.txt                     which build this is and what it can do
# Copy the "switch" folder to the root of the SD card. out\ is ignored: nothing of the game goes into git.
# Run it again after every Switch build (it replaces the NRO and the info file; the junction and toml are kept).
#   powershell -ExecutionPolicy Bypass -File tools\stage_switch_latest.ps1 [-Build app\out\switch] [-Status "text"]
param([string]$Build = "app\out\switch", [string]$Status = "")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$work = Split-Path -Parent $root
$nro = Join-Path $root "$Build\renut.nro"
if (-not (Test-Path -LiteralPath $nro)) { throw "No ${nro}: build the Switch NRO first (tools\build_switch.bat)." }
$stage = Join-Path $root "out\switch_latest"
$sd = Join-Path $stage "switch\burnout-nx"
New-Item -ItemType Directory -Force $sd | Out-Null
Copy-Item -LiteralPath $nro -Destination (Join-Path $sd "burnout-nx.nro") -Force
$toml = Join-Path $sd "renut.toml"
if (-not (Test-Path -LiteralPath $toml)) { Copy-Item -LiteralPath (Join-Path $root "app\burnout_switch.toml") -Destination $toml }
$gameRoot = Join-Path $sd "game_root"
$game = Join-Path $work "game"
if (-not (Test-Path -LiteralPath $gameRoot)) {
    if (-not (Test-Path -LiteralPath (Join-Path $game "default.xex"))) { throw "No extracted game at $game." }
    New-Item -ItemType Junction -Path $gameRoot -Target $game | Out-Null
}
$item = Get-Item -LiteralPath $nro
$info = @(
    "Burnout Revenge (burnout-nx): latest Switch build, staged $(Get-Date -Format 'yyyy-MM-dd HH:mm')",
    "NRO: burnout-nx.nro, $([math]::Round($item.Length / 1MB, 1)) MB, built $($item.LastWriteTime.ToString('yyyy-MM-dd HH:mm')) from $Build",
    "",
    "Copy the 'switch' folder to the root of the SD card (sdmc:/switch/burnout-nx/). game_root is a link to the",
    "extracted game folder on this PC: Explorer copies the game's files through it (about 3.8 GB).",
    "",
    "STATUS: $Status"
)
Set-Content -LiteralPath (Join-Path $stage "BUILD_INFO.txt") -Value $info -Encoding utf8
$lnk = Join-Path $work "Burnout NX - latest Switch build (copy to SD).lnk"
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($lnk)
$shortcut.TargetPath = $stage
$shortcut.Description = "Latest burnout-nx Switch build laid out for the SD card"
$shortcut.Save()
Write-Output "Staged $nro -> $sd; shortcut: $lnk"
# 2026-11-26 (the owner's request): every staged NRO is also kept in out\builds_archive, with the status as its note.
try { & (Join-Path $PSScriptRoot "archive_switch_build.ps1") -Build $Build -Notes $Status } catch { Write-Warning "Build archive: $_" }
