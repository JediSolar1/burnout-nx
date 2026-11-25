@echo off
rem burnout-nx: this machine's tool locations. Copy to tools\local_env.bat (ignored by git) and edit.
rem tools\pc_env.bat calls local_env.bat first and uses its own defaults for anything left unset.
rem Keep machine paths out of committed files.

rem Visual Studio 2022 Build Tools (MSVC headers and libraries, the bundled CMake and Ninja)
rem set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"

rem LLVM's bin folder, with forward slashes (clang 23.1.1 is the verified version)
rem set "LLVM_BIN=C:/Program Files/LLVM/bin"

rem The folder that holds python.exe (3.13 verified, with Pillow)
rem set "PYTHON_DIR=%LOCALAPPDATA%\Programs\Python\Python313"

rem devkitPro, with forward slashes (devkitA64, libnx, deko3d, uam)
rem set "DEVKITPRO=C:/devkitPro"

rem RenderDoc 1.46: its dxcompiler.dll emits SPIR-V and its plugins\spirv folder has glslangValidator and spirv-cross
rem set "RENDERDOC_DIR=D:\tools\RenderDoc_1.46_64"

rem Parallel compile jobs for the Switch builds (6 by default; 3 if the compiler crashes at random)
rem set "JOBS=6"
