# burnout-nx: prepares the ignored DXC binaries Renut's XenosRecomp links (app/thirdparty/reblue-XenosRecomp/
# thirdparty/dxc-bin) from what this PC already has. No download.
#   - dxc.exe, dxil.dll and the import library: the installed Windows SDK.
#   - dxcompiler.dll: RenderDoc 1.46's plugins/d3d12 copy (the DirectX Shader Compiler's release build 1.8.2407).
#     2026-11-22: the Windows SDK's dxcompiler.dll and dxc.exe are built WITHOUT SPIR-V code generation ("SPIR-V
#     CodeGen not available"), which Renut's Vulkan and deko3d shader caches need; RenderDoc's has it (checked through
#     the API: tools/dxc_spirv_api.py). Without RenderDoc the SDK's library is copied and only DXIL can be made.
# dxc.exe itself still rejects -spirv: the build's host shaders go through tools/dxc_spirv_api.py
# (-DRENUT_DXC_SPIRV_DLL=<that dxcompiler.dll>, app/src/renut_engine/gpu/gpu.cmake).
param([string]$SdkVersion = '10.0.26100.0', [string]$RenderDoc = $env:RENDERDOC_DIR)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $RenderDoc) {
    $work = Split-Path -Parent $root
    $RenderDoc = @('tools/RenderDoc_1.46_64', 'RenderDoc_1.46_64') | ForEach-Object { Join-Path $work $_ } |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $RenderDoc) { $RenderDoc = Join-Path $work 'tools/RenderDoc_1.46_64' }
}
$kits = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$dest = Join-Path $root 'app/thirdparty/reblue-XenosRecomp/thirdparty/dxc-bin'
function Copy-IfDifferent([string]$source, [string]$target) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $target) | Out-Null
    if (!(Test-Path -LiteralPath $target) -or
        (Get-FileHash -LiteralPath $source).Hash -ne (Get-FileHash -LiteralPath $target).Hash) {
        Copy-Item -LiteralPath $source -Destination $target -Force
    }
}
foreach ($name in @('dxc.exe', 'dxil.dll')) {
    Copy-IfDifferent (Join-Path $kits "bin/$SdkVersion/x64/$name") (Join-Path $dest "bin/x64/$name")
}
$spirvDll = Join-Path $RenderDoc 'plugins/d3d12/dxcompiler.dll'
if (Test-Path -LiteralPath $spirvDll) {
    Copy-IfDifferent $spirvDll (Join-Path $dest 'bin/x64/dxcompiler.dll')
    Write-Output "dxcompiler.dll from RenderDoc (SPIR-V capable): $spirvDll"
} else {
    Copy-IfDifferent (Join-Path $kits "bin/$SdkVersion/x64/dxcompiler.dll") (Join-Path $dest 'bin/x64/dxcompiler.dll')
    Write-Warning "No ${spirvDll}: the Windows SDK's dxcompiler.dll has no SPIR-V code generation"
}
Copy-IfDifferent (Join-Path $kits "Lib/$SdkVersion/um/x64/dxcompiler.lib") (Join-Path $dest 'lib/x64/dxcompiler.lib')
Write-Output 'Prepared local ignored DXC binaries.'
