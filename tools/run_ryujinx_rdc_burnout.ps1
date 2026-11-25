# burnout-nx (2026-11-24): tools/run_ryujinx.ps1 with RenderDoc captures of Ryujinx's Vulkan back end (banjo-nx's
# method, as the base's tools/run_ryujinx_rdc.ps1, which names Katamari's folders and deletes the SD logs): the
# layer is enabled in the emulator's environment only (VK_LAYER_PATH = RENDERDOC_DIR, VK_INSTANCE_LAYERS), and
# qrenderdoc runs tools/rdc_trigger.py, which takes captures -Times seconds after it connects. The captures are
# copied into the run's folder (capture_NN_frameN.rdc); read them with tools/rdc_run.ps1.
#   $env:RENDERDOC_DIR = '...\RenderDoc_1.46_64'
#   powershell -File tools/run_ryujinx_rdc_burnout.ps1 -Seconds 300 -Name rdc1 -Toml out/x.toml -Times "215"
# One isolated Burnout emulator correctness run. Never judge performance here.
param([int]$Seconds = 240, [string]$Name = '', [string]$Toml = '',
      [double]$MinCommitGB = 8, [string]$Build = 'switch-guard', [switch]$NoCopies, [string]$Times = '215')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (!$Name) { $Name = 'emu_' + (Get-Date -Format 'yyyyMMdd_HHmmss') }
if ($Name -notmatch '^[A-Za-z0-9][A-Za-z0-9_.-]*$' -or $Build -notmatch '^[A-Za-z0-9_-]+$') {
    throw 'Use a simple run name and build-folder name.'
}
if ($MinCommitGB -lt 8) { throw 'At least 8 GiB free commit is required.' }
$rdcDir = $env:RENDERDOC_DIR
if (!$rdcDir -or !(Test-Path -LiteralPath (Join-Path $rdcDir 'qrenderdoc.exe'))) { throw 'Set RENDERDOC_DIR to the RenderDoc folder.' }
$work = Split-Path -Parent $root
$ryu = if ($env:RYUJINX_EXE) { $env:RYUJINX_EXE } else {
    @('tools/ryujinx-banjo-nx-2026-10-21/build/Ryujinx.exe', 'ryujinx-banjo-nx-2026-10-21/build/Ryujinx.exe') |
        ForEach-Object { Join-Path $work $_ } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1 }
if (-not $ryu) { throw 'Ryujinx.exe not found: set RYUJINX_EXE.' }
$data = Join-Path $env:APPDATA 'Ryujinx/burnout'
$sd = Join-Path $data 'sdcard/switch/burnout-nx'
$nro = Join-Path $sd 'burnout-nx.nro'
$config = Join-Path $sd 'renut.toml'
$out = Join-Path $root "out/emu_runs/$Name"
$built = Join-Path $root "app/out/$Build/renut.nro"
$cache = Join-Path $root "app/out/$Build/CMakeCache.txt"
function Get-ActiveBuild {
    Get-Process -Name ninja,make,cmake,clang,'clang++',clang-cl,cl,cc1,cc1plus,aarch64-none-elf-gcc,aarch64-none-elf-g++ -ErrorAction SilentlyContinue
}
if (Get-Process -Name Ryujinx -ErrorAction SilentlyContinue) { throw 'A Ryujinx process already runs.' }
if (Get-ActiveBuild) { throw 'A build is active; emulator run refused.' }
$freeCommit = (Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory / 1MB
if ($freeCommit -lt $MinCommitGB) { throw "Free commit $freeCommit GiB is below $MinCommitGB GiB." }
if (!(Test-Path -LiteralPath $ryu) -or !(Test-Path -LiteralPath $built)) { throw 'Missing emulator or NRO.' }
if (Test-Path -LiteralPath $out) { throw 'Run output already exists; choose a new name.' }
if (!$Toml -or !(Test-Path -LiteralPath $Toml)) { throw 'Supply the complete verification TOML for this run.' }
# burnout-nx (2026-11-22): -NoCopies allows a build without the guard forms ONLY while the port has no localized copy
# and no hand native at all (the three lists hold comments only): there is then nothing for a guard to compare, and a
# boot-log run of the everyday build says the same as the guard build's would. With any copy listed it throws.
$needGuard = $true
if ($NoCopies) {
    foreach ($list in 'localized.txt', 'localized_bulk.txt', 'hand.txt') {
        $entries = Get-Content -LiteralPath (Join-Path $root "app/src/cpu/hot/$list") |
            Where-Object { $_.Trim() -and $_.Trim() -notmatch '^#' }
        if ($entries) { throw "-NoCopies refused: $list names copies. Use the guard build." }
    }
    $needGuard = $false
}
if ($needGuard -and ((Select-String -LiteralPath $cache -Pattern '^SASRT_HOT_IN_PLACE:BOOL=ON$' -Quiet) -or
    !(Select-String -LiteralPath $cache -Pattern '^SASRT_HOT_GUARD_FORMS:BOOL=ON$' -Quiet))) {
    throw 'Use a guard build with SASRT_HOT_GUARD_FORMS=ON and SASRT_HOT_IN_PLACE=OFF.'
}
if ((Get-PSDrive -Name ([IO.Path]::GetPathRoot($root).Substring(0,1))).Free -lt 1GB) {
    throw 'Less than 1 GiB disk space; do not start captures.'
}
New-Item -ItemType Directory -Force $sd | Out-Null
New-Item -ItemType Directory $out | Out-Null
$hadConfig = Test-Path -LiteralPath $config
$original = $null
if ($hadConfig) { $original = [IO.File]::ReadAllBytes($config) }
$p = $null
$q = $null
$started = Get-Date
$logs = Join-Path $sd 'logs'
try {
    # Archive only this port's log directory, never delete logs or traverse game_root.
    if (Test-Path -LiteralPath $logs) {
        $item = Get-Item -LiteralPath $logs
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Refusing a linked logs directory.' }
        $resolved = [IO.Path]::GetFullPath($logs)
        if (!$resolved.StartsWith([IO.Path]::GetFullPath($sd) + [IO.Path]::DirectorySeparatorChar,
                                  [StringComparison]::OrdinalIgnoreCase)) { throw 'Logs path escaped port SD.' }
        Move-Item -LiteralPath $resolved -Destination (Join-Path $out 'previous_sd_logs')
    }
    Copy-Item -LiteralPath $built -Destination $nro -Force
    Copy-Item -LiteralPath $Toml -Destination $config -Force
    Copy-Item -LiteralPath $Toml -Destination (Join-Path $out 'run.toml')
    $env:VK_LAYER_PATH = $rdcDir
    $env:VK_INSTANCE_LAYERS = 'VK_LAYER_RENDERDOC_Capture'
    $env:ENABLE_VULKAN_RENDERDOC_CAPTURE = '1'
    $p = Start-Process -FilePath $ryu -ArgumentList @('-r', "`"$data`"", "`"$nro`"") -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $out 'ryujinx_stdout.txt') `
        -RedirectStandardError (Join-Path $out 'ryujinx_stderr.txt')
    Remove-Item Env:\VK_LAYER_PATH, Env:\VK_INSTANCE_LAYERS, Env:\ENABLE_VULKAN_RENDERDOC_CAPTURE
    $env:RDC_OUT = $out
    $env:RDC_TIMES = $Times
    $q = Start-Process -FilePath (Join-Path $rdcDir 'qrenderdoc.exe') `
        -ArgumentList @('--python', "`"$(Join-Path $root 'tools\rdc_trigger.py')`"") -PassThru -WindowStyle Minimized
    Write-Output "Started own Ryujinx PID $($p.Id) and qrenderdoc PID $($q.Id), free commit $freeCommit GiB."
    $deadline = $started.AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline -and !$p.HasExited) {
        Start-Sleep -Seconds 2
        if (Get-ActiveBuild) {
            'VOID: another session began compiling during this run.' | Set-Content (Join-Path $out 'VOID.txt')
            break
        }
    }
} finally {
    if ($p -and !$p.HasExited) { Stop-Process -Id $p.Id -Force; $p.WaitForExit() }
    Start-Sleep -Seconds 3
    if ($q -and !$q.HasExited) { Stop-Process -Id $q.Id -Force }
    Remove-Item Env:\VK_LAYER_PATH, Env:\VK_INSTANCE_LAYERS, Env:\ENABLE_VULKAN_RENDERDOC_CAPTURE -ErrorAction SilentlyContinue
    if ($hadConfig) { [IO.File]::WriteAllBytes($config, $original) }
    elseif (Test-Path -LiteralPath $config) { Remove-Item -LiteralPath $config }
    if (Test-Path -LiteralPath $logs) { Copy-Item -LiteralPath $logs -Destination (Join-Path $out 'logs') -Recurse }
    # Copy only known capture directories, without following the game-data junction.
    foreach ($folder in @($sd, (Join-Path $sd 'capturas'))) {
        Get-ChildItem -LiteralPath $folder -Filter '*.png' -File -ErrorAction SilentlyContinue |
            Where-Object { $_.LastWriteTime -ge $started } |
            Copy-Item -Destination $out -Force
    }
}
Write-Output "Run saved to $out; SD TOML restored."
