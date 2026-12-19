@echo off
set "SASRT_REG_LIVENESS_EXIT_ABI=1"
set "SASRT_REG_LIVENESS_HOOKS_ABI=1"
set "BANJO_DEAD_DEFS_NO_ABI=1"
rem Sets up the Windows host toolchain for building ReXGlue projects:
rem   - MSVC headers/libs + Windows SDK (VS 2022 Build Tools, vcvars64)
rem   - VS-bundled CMake and Ninja (never the MSYS2 cmake: it mangles Windows paths)
rem   - LLVM 23 driving the MSVC ABI (-target x86_64-pc-windows-msvc), linked with lld-link
rem Usage: call tools\pc_env.bat, then run cmake with %REX_CMAKE_COMPILERS%.
rem burnout-nx (2026-11-24): this machine's locations come from tools\local_env.bat when it exists (ignored by git;
rem copy tools\local_env.example.bat). Anything it leaves unset gets the standard install location below.
if exist "%~dp0local_env.bat" call "%~dp0local_env.bat"
if not defined VSROOT set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
if not defined LLVM_BIN set "LLVM_BIN=C:/Program Files/LLVM/bin"
if not defined PYTHON_DIR set "PYTHON_DIR=%LOCALAPPDATA%\Programs\Python\Python313"
rem devkitPro's installer sets DEVKITPRO to an MSYS path (/opt/devkitpro) that CMake on Windows cannot use.
if not defined DEVKITPRO set "DEVKITPRO=C:/devkitPro"
if "%DEVKITPRO:~0,1%"=="/" set "DEVKITPRO=C:/devkitPro"
rem RenderDoc 1.46 (its dxcompiler.dll emits SPIR-V; plugins\spirv has glslangValidator and spirv-cross): beside the
rem repository under tools\, or directly beside it.
if not defined RENDERDOC_DIR if exist "%~dp0..\..\tools\RenderDoc_1.46_64\qrenderdoc.exe" set "RENDERDOC_DIR=%~dp0..\..\tools\RenderDoc_1.46_64"
if not defined RENDERDOC_DIR if exist "%~dp0..\..\RenderDoc_1.46_64\qrenderdoc.exe" set "RENDERDOC_DIR=%~dp0..\..\RenderDoc_1.46_64"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "PATH=%PYTHON_DIR%;%PATH%"
rem GCC's LTO link runs its parallel jobs (-flto=N) through `make`, and one at a time without a word when it finds none:
rem devkitPro's, at the end of PATH so that nothing else of MSYS2 comes before the tools above.
if exist "%DEVKITPRO:/=\%\msys2\usr\bin\make.exe" set "PATH=%PATH%;%DEVKITPRO:/=\%\msys2\usr\bin"
set "PYTHON_EXE=%PYTHON_DIR%/python.exe"
set "PYTHON_EXE=%PYTHON_EXE:\=/%"
set REX_CMAKE_COMPILERS="-DCMAKE_C_COMPILER=%LLVM_BIN%/clang.exe" "-DCMAKE_CXX_COMPILER=%LLVM_BIN%/clang++.exe" -DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_CXX_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_LINKER_TYPE=LLD "-DCMAKE_RC_COMPILER=%LLVM_BIN%/llvm-rc.exe" "-DCMAKE_AR=%LLVM_BIN%/llvm-ar.exe" "-DCMAKE_C_FLAGS=-march=x86-64-v2" "-DCMAKE_CXX_FLAGS=-march=x86-64-v2" "-DPYTHON_EXECUTABLE=%PYTHON_EXE%" "-DPython3_EXECUTABLE=%PYTHON_EXE%" -DFETCHCONTENT_FULLY_DISCONNECTED=ON
rem New build folders: the renderer hooks on, and RenderDoc's SPIR-V tools when RenderDoc is found (forward slashes
rem for CMake). tools\build_pc.bat and tools\build_switch.bat pass this at a folder's first configure.
set "BURNOUT_CMAKE_NEW_FOLDER=-DBURNOUT_RENUT_HOOKS=ON"
if defined RENDERDOC_DIR call :renderdoc_args
rem The code generator writes the loaded game image here (tools\post_codegen.py: ro_constants.py and the entry modes
rem of flush_mode_flow.py read it). Game data: never committed or distributed.
set "REXGLUE_DUMP_IMAGE=%~dp0..\out\renut_image.bin"
exit /b 0

:renderdoc_args
for %%I in ("%RENDERDOC_DIR%") do set "RENDERDOC_DIR=%%~fI"
set "RENDERDOC_FWD=%RENDERDOC_DIR:\=/%"
if exist "%RENDERDOC_DIR%\plugins\spirv\glslangValidator.exe" set BURNOUT_CMAKE_NEW_FOLDER=%BURNOUT_CMAKE_NEW_FOLDER% "-DBANJO_GLSLANG_VALIDATOR=%RENDERDOC_FWD%/plugins/spirv/glslangValidator.exe"
if exist "%RENDERDOC_DIR%\plugins\d3d12\dxcompiler.dll" set BURNOUT_CMAKE_NEW_FOLDER=%BURNOUT_CMAKE_NEW_FOLDER% "-DRENUT_DXC_SPIRV_DLL=%RENDERDOC_FWD%/plugins/d3d12/dxcompiler.dll"
exit /b 0
