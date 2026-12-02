# burnout-nx-installer: builds the port's General Release and Tester NROs for one port commit, on the self-hosted
# runner the release workflow (.github/workflows/nro-release.yml) runs on. It cannot run on GitHub's own machines:
# code generation and the shader dump read the game's default.xex and disc files, which never leave this PC, and the
# build needs about 60 GB and hours.
#
#   pwsh tools/ci/build_nros.ps1 -Ref <port commit or branch> -Version 0.2.0 -OutDir <folder>
#
# The runner's machine provides (environment variables, set where the runner service is installed, never secrets):
#   BURNOUT_PORT_WORKSPACE  a checkout of JediSolar1/burnout-nx used ONLY by this pipeline, set up once by hand as the
#                           port's BUILDING.md says (app\assets linked to the game, tools, deko3d tools). Its git
#                           remote's credentials are the PC's own; the workflow passes no token to it.
#   BURNOUT_GAME_DIR        the extracted disc (only read: for the release list's file names and sizes).
# Steps, the port's own (docs/building.md sections 2-4): build_host, build_pc (code generation and the post-codegen
# passes when they are due), switch_shaders.ps1, build_switch.bat (the everyday build), then make_release.ps1 twice
# (-Kind playable and -Kind debug: the same machine code, the two settings files), the NROs copied to OutDir.
# One heavy build at a time on this PC: it waits while another build (ninja, clang, the compiler) runs.
param([Parameter(Mandatory)][string]$Ref, [Parameter(Mandatory)][string]$Version, [Parameter(Mandatory)][string]$OutDir,
      [int]$WaitMinutes = 120, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+([.-][A-Za-z0-9.]+)?$') { throw "version '$Version' is not X.Y.Z" }
$ws = $env:BURNOUT_PORT_WORKSPACE
if (-not $ws -or -not (Test-Path -LiteralPath (Join-Path $ws 'tools\build_switch.bat'))) {
    throw 'BURNOUT_PORT_WORKSPACE is not set to a prepared burnout-nx checkout (see docs/releases.md of the installer)'
}

# Never touch a checkout with someone's work in it.
Push-Location $ws
try {
    $dirty = git status --porcelain --untracked-files=no
    if ($dirty) { throw "the pipeline workspace has uncommitted changes; it must be used only by this pipeline" }

    # One heavy build at a time.
    $deadline = (Get-Date).AddMinutes($WaitMinutes)
    while ($true) {
        $busy = Get-Process -Name ninja, clang, clang++, 'aarch64-none-elf-g++', cc1plus, lld-link, cmake -ErrorAction SilentlyContinue
        if (-not $busy) { break }
        if ((Get-Date) -gt $deadline) { throw "another build is still running after $WaitMinutes minutes: $($busy.Name -join ', ')" }
        Write-Output "Another build is running ($($busy.Name | Sort-Object -Unique)); waiting..."
        Start-Sleep -Seconds 60
    }

    git fetch --quiet origin $Ref
    if ($LASTEXITCODE -ne 0) { throw "git fetch $Ref failed" }
    git checkout --quiet --detach FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { throw 'git checkout failed' }
    $commit = (git rev-parse HEAD).Trim()
    Write-Output "Port commit $commit"

    if (-not $SkipBuild) {
        $env:NO_ARCHIVE = '1'   # the owner's NRO archive is for hand builds
        foreach ($step in @('tools\build_host.bat', 'tools\build_pc.bat')) {
            Write-Output "== $step"
            cmd /c $step
            if ($LASTEXITCODE -ne 0) { throw "$step failed ($LASTEXITCODE)" }
        }
        Write-Output '== tools\switch_shaders.ps1'
        powershell -NoProfile -ExecutionPolicy Bypass -File tools\switch_shaders.ps1
        if ($LASTEXITCODE -ne 0) { throw "switch_shaders.ps1 failed ($LASTEXITCODE)" }
        Write-Output '== tools\build_switch.bat'
        cmd /c 'tools\build_switch.bat -- -k 0'
        if ($LASTEXITCODE -ne 0) {
            # clang on this PC crashes at random (docs/burnout-notes.md): one retry
            cmd /c 'tools\build_switch.bat -- -k 0'
            if ($LASTEXITCODE -ne 0) { throw "build_switch.bat failed ($LASTEXITCODE)" }
        }
    }

    New-Item -ItemType Directory -Force $OutDir | Out-Null
    $stamp = Get-Date -Format 'yyyyMMddHHmmss'
    $made = @{}
    foreach ($v in @(@{ name = 'general'; kind = 'playable' }, @{ name = 'tester'; kind = 'debug' })) {
        $rel = "ci-$Version-$($v.name)-$stamp"
        powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_release.ps1 -Name $rel -Kind $v.kind -Build 'app\out\switch' `
            -Notes "installer pipeline, $Version, commit $commit"
        if ($LASTEXITCODE -ne 0) { throw "make_release.ps1 ($($v.kind)) failed" }
        $nro = Join-Path $ws "out\releases\$rel\switch\burnout-nx\burnout-nx.nro"
        $dst = Join-Path $OutDir "$($v.name).nro"
        Copy-Item -LiteralPath $nro -Destination $dst -Force
        $made[$v.name] = $dst
    }
    $info = [ordered]@{ commit = $commit; version = $Version; build_kind = 'everyday'; general = $made.general; tester = $made.tester }
    $info | ConvertTo-Json | Set-Content -Encoding utf8 (Join-Path $OutDir 'build.json')
    Write-Output "NROs in $OutDir (commit $commit)"
} finally {
    Pop-Location
}
