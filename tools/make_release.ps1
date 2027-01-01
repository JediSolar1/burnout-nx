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
#       -Build app\out\switch-pgo-use [-Notes "text"] [-Mod jukebox=<folder>[,other=<folder>]]
# -Mod (0.5.0): mods put in the package, each "id=folder": the folder as it goes on the card
# (switch\burnout-nx\mods\<id>\), for a plugin mod with its built Switch module (mod.ini's module_switch) in it.
# The release is refused when a plugin mod's module is missing. PC modules and build by-products (.dll .lib .map .elf
# .pdb) are left out. Every mod file's SHA-256 goes into RELEASE_INFO.txt. A module is a build output: local only,
# like the NRO, until the owner decides otherwise.
param([Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][ValidateSet('debug', 'playable')][string]$Kind,
      [string]$Build = "app\out\switch-pgo-use", [string]$Notes = "", [string]$Author = "JediSolar",
      [string]$Title = "Burnout Revenge", [string[]]$Mod = @())
$ErrorActionPreference = "Stop"
if ($Name -notmatch '^[A-Za-z0-9][A-Za-z0-9_.-]*$') { throw "Use a simple release name." }
$root = Split-Path -Parent $PSScriptRoot
$work = Split-Path -Parent $root
$b = Join-Path $root $Build
$elf = Join-Path $b "renut.stripped.elf"
if (-not (Test-Path -LiteralPath $elf)) { throw "no renut.stripped.elf in $b (build it first)" }
if ($Kind -eq 'playable' -and (Select-String -LiteralPath (Join-Path $b 'CMakeCache.txt') -Pattern '^BURNOUT_TEST_PAGES:BOOL=ON' -Quiet)) {
    throw "$b has the test pages: configure it with -DBURNOUT_TEST_PAGES=OFF"
}
$dkp = if ($env:DEVKITPRO -and (Test-Path -LiteralPath "$env:DEVKITPRO\tools\bin\elf2nro.exe")) { $env:DEVKITPRO } else { "C:\devkitPro" }
$nacptool = Join-Path $dkp "tools\bin\nacptool.exe"
$elf2nro = Join-Path $dkp "tools\bin\elf2nro.exe"
foreach ($t in $nacptool, $elf2nro) { if (-not (Test-Path -LiteralPath $t)) { throw "missing $t" } }
$icon = Join-Path $root "tools\switch\icon\burnout_icon.jpg"
if (-not (Test-Path -LiteralPath $icon)) { $icon = Join-Path $dkp "libnx\default_icon.jpg" }

$out = Join-Path $root "out\releases\$Name"
if (Test-Path -LiteralPath $out) { throw "$out exists: a release is made once (pick the next number)" }
# The mods, checked before anything is written.
$modList = @()
foreach ($m in ($Mod | ForEach-Object { $_ -split ',' } | Where-Object { $_ })) {
    $id, $folder = $m -split '=', 2
    if ($id -notmatch '^[a-z0-9][a-z0-9_-]*$' -or -not $folder) { throw "-Mod wants id=folder (got '$m')" }
    if (-not (Test-Path -LiteralPath (Join-Path $folder 'mod.ini'))) { throw "no mod.ini in $folder" }
    $ini = Get-Content -LiteralPath (Join-Path $folder 'mod.ini')
    $module = ($ini | Where-Object { $_ -match '^\s*module_switch\s*=\s*(\S+)' } | ForEach-Object { $Matches[1] } | Select-Object -First 1)
    if (($ini -match '^\s*kind\s*=\s*plugin') -and (-not $module -or -not (Test-Path -LiteralPath (Join-Path $folder $module)))) {
        throw "the plugin mod '$id' has no Switch module ($module) in $folder (build it: plugins\build_plugin.py)"
    }
    $modList += [pscustomobject]@{ Id = $id; Folder = (Resolve-Path -LiteralPath $folder).Path }
}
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
$modLines = @()
foreach ($m in $modList) {
    $dst = Join-Path $sd "mods\$($m.Id)"
    foreach ($f in Get-ChildItem -LiteralPath $m.Folder -Recurse -File) {
        if ($f.Extension -in '.dll', '.lib', '.map', '.elf', '.pdb', '.exp') { continue }
        $rel = $f.FullName.Substring($m.Folder.Length).TrimStart('\')
        $to = Join-Path $dst $rel
        New-Item -ItemType Directory -Force (Split-Path -Parent $to) | Out-Null
        Copy-Item -LiteralPath $f.FullName -Destination $to
        $modLines += "mod:      $($m.Id)/$($rel -replace '\\', '/')  SHA-256 $((Get-FileHash -LiteralPath $to -Algorithm SHA256).Hash), $($f.Length) bytes"
    }
}
if ($modList.Count) {
    $readme += "`n`nMods in this package: $(($modList | ForEach-Object { $_.Id }) -join ', ') (sdmc:/switch/burnout-nx/mods/). A mod is switched on or off in the`ngame (Pause > Options > MODS) and the change applies at the next start. Each mod's folder has its own README.`nCopying this package over an older one replaces the mod's own files; your songs stay, and a settings file you`nchanged is replaced by the package's (keep a copy of mods/<mod>/config if you changed it).`n"
}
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
$(if ($modLines.Count) { ($modLines -join "`n") + "`n" })Local only: holds the recompiled game code. Never commit, upload or attach it.
"@
[IO.File]::WriteAllText((Join-Path $out "RELEASE_INFO.txt"), $info, $utf8)

# The shortcut goes into the work folder's "Shortcuts" folder when there is one (2026-12-02), else beside the checkouts.
$lnkDir = if (Test-Path -LiteralPath (Join-Path $work "Shortcuts") -PathType Container) { Join-Path $work "Shortcuts" } else { $work }
$lnk = Join-Path $lnkDir "Burnout NX - $Name.lnk"
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($lnk)
$shortcut.TargetPath = $out
$shortcut.Description = "Burnout NX $Name (copy its switch folder to the SD card)"
$shortcut.Save()
Write-Output "Release $Name ($Kind): $out; NRO $($hash.Substring(0, 12)); shortcut $lnk"
