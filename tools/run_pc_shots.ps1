# burnout-nx (2026-11-22): tools/run_pc.ps1 with window screenshots, for runs on the SDK's emulated GPU
# (banjo_renderer = "emulated"), where the app's own PNG capture (nfsmw_captura_cada_s) has no image to take.
# Only the game's own window is captured: when the process or its window is gone no shot is taken (tools/screenshot.ps1
# alone falls back to the whole screen, which would capture the owner's desktop).
#   powershell -File tools/run_pc_shots.ps1 -Seconds 120 -Name boot4 -Every 15 [-Extra "..."]
param([int]$Seconds = 90, [string]$Name = "run", [int]$Every = 15,
      [string]$Extra = "--banjo_renderer=emulated --gpu_plugin=xenos")
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root "app\out\pc\renut.exe"
$logs = Join-Path $root "out\pc_runs\$Name"
New-Item -ItemType Directory -Force $logs | Out-Null
$job = Start-Job -ArgumentList $PSScriptRoot, $Seconds, $Name, $Every, $Extra {
    param($tools, $s, $n, $e, $x)
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $tools 'run_pc.ps1') -Seconds $s -Name $n -Every $e -Visible -Extra $x
}
$deadline = (Get-Date).AddSeconds($Seconds - 3)
$index = 0
Start-Sleep -Seconds ([Math]::Min($Every, 8))
while ((Get-Date) -lt $deadline) {
    $p = Get-Process -Name renut -ErrorAction SilentlyContinue |
         Where-Object { $_.Path -eq $exe -and $_.MainWindowHandle -ne 0 } | Select-Object -First 1
    if (-not $p) {
        if ($job.State -ne 'Running') { break }
        Start-Sleep -Seconds 1
        continue
    }
    $out = Join-Path $logs ("shot{0:D2}.png" -f $index)
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'screenshot.ps1') -Out $out -Process renut -PathLike $exe | Out-Null
    $index++
    Start-Sleep -Seconds $Every
}
Wait-Job $job -Timeout 30 | Out-Null
Receive-Job $job | Select-Object -First 2
Remove-Job $job -Force
Write-Output "$index window shots in $logs"
