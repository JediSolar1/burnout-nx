# burnout-nx (2026-11-27, the owner's request): a numbered local release made from one finished Switch build, in two
# kinds, with a shortcut to each in the work folder:
#   debug     for testers: logs, the profiler and stack sampling on, the frame-rate counter shown, and a README that
#             says which files to send back (they feed the optimising work: profiles, PGO).
#   playable  for players: no log files, no profiler, no counter.
# Both are the SAME machine code: the build's renut.stripped.elf packed again with its own version text (nacptool and
# elf2nro, as sdk/cmake/rexglue_switch.cmake does), next to a renut.toml of its kind. Nothing is compiled.
#   out\releases\<name>\
#     switch\burnout-nx\burnout-nx.nro, renut.toml (debug also: logs\rex\stacks_profile.flag)
#     README.txt          what it is, how to install it, and for debug what to send back
#     RELEASE_INFO.txt    the build folder, the commit, SHA-256 of the NRO, the notes given
# out\ is ignored by git. A release holds the recompiled game code: never commit, upload or attach it.
#   powershell -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name debug-beta-0.0.1 -Kind debug `
#       -Build app\out\switch-pgo-use [-Notes "text"]
param([Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][ValidateSet('debug', 'playable')][string]$Kind,
      [string]$Build = "app\out\switch-pgo-use", [string]$Notes = "", [string]$Author = "JediSolar",
      [string]$Title = "Burnout Revenge")
$ErrorActionPreference = "Stop"
if ($Name -notmatch '^[A-Za-z0-9][A-Za-z0-9_.-]*$') { throw "Use a simple release name." }
$root = Split-Path -Parent $PSScriptRoot
$work = Split-Path -Parent $root
$b = Join-Path $root $Build
$elf = Join-Path $b "renut.stripped.elf"
if (-not (Test-Path -LiteralPath $elf)) { throw "no renut.stripped.elf in $b (build it first)" }
$dkp = if ($env:DEVKITPRO -and (Test-Path -LiteralPath "$env:DEVKITPRO\tools\bin\elf2nro.exe")) { $env:DEVKITPRO } else { "C:\devkitPro" }
$nacptool = Join-Path $dkp "tools\bin\nacptool.exe"
$elf2nro = Join-Path $dkp "tools\bin\elf2nro.exe"
foreach ($t in $nacptool, $elf2nro) { if (-not (Test-Path -LiteralPath $t)) { throw "missing $t" } }
$icon = Join-Path $root "tools\switch\icon\burnout_icon.jpg"
if (-not (Test-Path -LiteralPath $icon)) { $icon = Join-Path $dkp "libnx\default_icon.jpg" }

$out = Join-Path $root "out\releases\$Name"
if (Test-Path -LiteralPath $out) { throw "$out exists: a release is made once (pick the next number)" }
$sd = Join-Path $out "switch\burnout-nx"
New-Item -ItemType Directory -Force $sd | Out-Null
$nacp = Join-Path $out "release.nacp"
& $nacptool --create $Title $Author $Name $nacp | Out-Null
if ($LASTEXITCODE -ne 0) { throw "nacptool failed" }
$nro = Join-Path $sd "burnout-nx.nro"
& $elf2nro $elf $nro "--nacp=$nacp" "--icon=$icon" | Out-Null
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $nro)) { throw "elf2nro failed" }
Remove-Item -LiteralPath $nacp

$utf8 = New-Object System.Text.UTF8Encoding($false)
if ($Kind -eq 'debug') {
    $toml = @"
# Burnout Revenge, $Name (tester build). Player settings; delete a line to get its default back.
frame_cap = "Off"
language = "System"
banjo_renut_render_height_handheld = 720
banjo_renut_render_height_docked = 720
# Tester settings: the frame-rate counter, and the log and profile files this build is for.
banjo_show_fps = true
log_file_writer = true
# Lets switch-frame-tap stream or record the screen to a PC (uncompressed R8G8B8A8 frames; a little GPU bandwidth).
banjo_frame_tap = true
"@
    New-Item -ItemType Directory -Force (Join-Path $sd "logs\rex") | Out-Null
    [IO.File]::WriteAllText((Join-Path $sd "logs\rex\stacks_profile.flag"), "1", $utf8)
    $readme = @"
Burnout Revenge for Nintendo Switch: $Name (tester build)

This build records what the game does so the port can be made faster. Play it as you would play the game, the more
of it the better: different event types, split screen, long sessions.

Install
  1. Copy the "switch" folder to the root of your SD card (merge it with the one there).
  2. Put your own extracted copy of the game in sdmc:/switch/burnout-nx/game_root (default.xex and the game's folders).
     This package holds no game files.
  3. Start "Burnout Revenge" from the homebrew menu, with the menu opened in application mode (hold R on a game).

What to send back after playing (with the game closed)
  sdmc:/switch/burnout-nx/logs/renut_NNN.log        one per session; the newest numbers
  sdmc:/switch/burnout-nx/logs/rex/rex_profile.log  the last session's profile (rex_profile.prev.log: the one before)
  sdmc:/switch/burnout-nx/logs/rex/rex_stderr.log
  sdmc:/switch/burnout-nx/deko3d.log
  and a few words: what you played, docked or handheld, where it slowed down or looked wrong.

Notes
  - The frame-rate counter is shown on purpose. Stack sampling is on (logs/rex/stacks_profile.flag) and costs a little
    speed; delete that file to turn it off.
  - The port's own menu opens with A+B+X+Y+L+R held together.
  - Recording a session for us: this build works with switch-frame-tap (a sysmodule that streams the screen to a PC
    over USB or the network; github.com/TomasUribe/switch-frame-tap). Install it as its README says, start the game
    from the homebrew menu in application mode, and record with the viewer (R). The log line "Debugger attached: yes"
    means it is streaming. To turn it off, set banjo_frame_tap = false in renut.toml.
  - If the console sleeps during a session the log simply stops there.
"@
} else {
    $toml = @"
# Burnout Revenge, $Name. Player settings; delete a line to get its default back.
frame_cap = "Off"
language = "System"
banjo_renut_render_height_handheld = 720
banjo_renut_render_height_docked = 720
banjo_show_fps = false
log_file_writer = false
"@
    $readme = @"
Burnout Revenge for Nintendo Switch: $Name

Install
  1. Copy the "switch" folder to the root of your SD card (merge it with the one there).
  2. Put your own extracted copy of the game in sdmc:/switch/burnout-nx/game_root (default.xex and the game's folders).
     This package holds no game files.
  3. Start "Burnout Revenge" from the homebrew menu, with the menu opened in application mode (hold R on a game).

Settings are in sdmc:/switch/burnout-nx/renut.toml: frame_cap ("Off", "30", "60"), the language and the picture
height in handheld and docked mode. This build writes no log files and shows no counters. If you want to help with
testing, use the debug-beta build instead.
"@
}
[IO.File]::WriteAllText((Join-Path $sd "renut.toml"), ($toml -replace "`r`n", "`n"), $utf8)
[IO.File]::WriteAllText((Join-Path $out "README.txt"), $readme, $utf8)

Push-Location $root
$commit = (& git rev-parse --short HEAD 2>$null)
$dirty = [bool](& git status --porcelain -- app sdk 2>$null)
Pop-Location
$hash = (Get-FileHash -LiteralPath $nro -Algorithm SHA256).Hash
$elfHash = (Get-FileHash -LiteralPath $elf -Algorithm SHA256).Hash
$info = @"
release:  $Name ($Kind)
made:     $(Get-Date -Format "yyyy-MM-dd HH:mm")
build:    $Build
commit:   $commit$(if ($dirty) { " (app or sdk had uncommitted changes)" })
NRO:      SHA-256 $hash, $((Get-Item -LiteralPath $nro).Length) bytes
code:     SHA-256 $elfHash (renut.stripped.elf: the same in every release made from this build)
notes:    $Notes
Local only: holds the recompiled game code. Never commit, upload or attach it.
"@
[IO.File]::WriteAllText((Join-Path $out "RELEASE_INFO.txt"), $info, $utf8)

$lnk = Join-Path $work "Burnout NX - $Name.lnk"
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($lnk)
$shortcut.TargetPath = $out
$shortcut.Description = "Burnout NX $Name (copy its switch folder to the SD card)"
$shortcut.Save()
Write-Output "Release $Name ($Kind): $out; NRO $($hash.Substring(0, 12)); shortcut $lnk"
