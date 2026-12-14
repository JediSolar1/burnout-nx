@echo off
rem burnout-nx MP-B: builds Xerenge's standalone lobby server (ealobby, GPL-3.0-or-later) for Windows from a Xerenge
rem checkout, with the clang that builds burnout-nx. Run tools\pc_env.bat first. Nothing is downloaded.
rem   tools\mp\build_ealobby.bat <Xerenge checkout> [output name, default ealobby.exe]
rem MP-B 0.2.0: the source built is a copy with burnout-nx's additions (tools\mp\bnx_lobby.py: names, room
rem passwords, the room list), written to out\ealobby\src.
rem Result: out\ealobby\<output name> (see docs\multiplayer-server.md). A server that is running keeps its file
rem locked: stop it first or give another output name.
setlocal
if "%~1"=="" (
  echo usage: tools\mp\build_ealobby.bat ^<Xerenge checkout^> [output name]
  exit /b 2
)
set "XR=%~1\rexglue"
if not exist "%XR%\tools\ealobby\main.cpp" (
  echo build_ealobby: %XR%\tools\ealobby\main.cpp not found
  exit /b 2
)
set "EXE=%~2"
if "%EXE%"=="" set "EXE=ealobby.exe"
if "%LLVM_BIN%"=="" set "LLVM_BIN=C:\Program Files\LLVM\bin"
if not exist out\ealobby mkdir out\ealobby
python tools\mp\bnx_lobby.py "%~1" out\ealobby\src
if errorlevel 1 (
  echo build_ealobby: the source copy could not be made
  exit /b 1
)
set "XS=out\ealobby\src"
"%LLVM_BIN%\clang++.exe" --target=x86_64-pc-windows-msvc -std=c++20 -O2 -D_CRT_SECURE_NO_WARNINGS -D_WIN32_WINNT=0x0601 ^
  -I "%XS%" "%XS%\main.cpp" "%XS%\ealobby\aries.cpp" "%XS%\ealobby\locker.cpp" ^
  "%XS%\ealobby\news.cpp" "%XS%\ealobby\server.cpp" -lws2_32 -fuse-ld=lld -o "out\ealobby\%EXE%"
if errorlevel 1 (
  echo build_ealobby: the build failed
  exit /b 1
)
echo build_ealobby: out\ealobby\%EXE%
