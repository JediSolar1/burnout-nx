@echo off
rem Configure + build Burnout's Windows Vulkan app against this port's SDK.
rem Usage: tools\build_pc.bat [extra cmake --build args]
rem   BUILD_DIR (env) defaults to app\out\pc; REXSDK_DIR defaults to this port's sdk.
rem   RENUT (env) = ON builds Renut's renderer in (BANJO_RENUT_RENDERER); default OFF until its hooks are at
rem   Burnout's addresses (docs/burnout-notes.md). Renderer mapping is not yet qualified.
call "%~dp0pc_env.bat" || exit /b 1
set "ROOT=%~dp0.."
if "%BUILD_DIR%"=="" set "BUILD_DIR=%ROOT%\app\out\pc"
if "%REXSDK_DIR%"=="" set "REXSDK_DIR=%ROOT%\sdk"
rem 2026-11-22: default ON. The app links only with Renut's sources in (display_sync, frame_stats); its hooks stay
rem unregistered (BURNOUT_RENUT_HOOKS OFF) and banjo_renderer = "emulated" runs the SDK's GPU as the boot diagnostic.
if "%RENUT%"=="" set "RENUT=ON"
rem burnout-nx (2026-11-24): a new folder gets the renderer hooks and RenderDoc's SPIR-V tools from pc_env.bat
rem (BURNOUT_CMAKE_NEW_FOLDER), and consumes an existing generated tree when CODEGEN=OFF is set.
set "CODEGEN_ARG="
if /i "%CODEGEN%"=="OFF" set "CODEGEN_ARG=-DREXGLUE_AUTO_CODEGEN=OFF"
if not exist "%BUILD_DIR%\CMakeCache.txt" (
  cmake -S "%ROOT%\app" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_USE_D3D12=OFF -DREXGLUE_USE_VULKAN=ON "-DREXSDK_DIR=%REXSDK_DIR%" -DBANJO_RENUT_RENDERER=%RENUT% %BURNOUT_CMAKE_NEW_FOLDER% %CODEGEN_ARG% %CMAKE_EXTRA% || exit /b 1
)
cmake --build "%BUILD_DIR%" -j 6 %*
