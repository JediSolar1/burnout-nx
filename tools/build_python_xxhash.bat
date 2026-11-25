@echo off
setlocal
call "%~dp0pc_env.bat" || exit /b 1
if not exist "%~dp0..\out\python" mkdir "%~dp0..\out\python"
"%LLVM_BIN%/clang.exe" -target x86_64-pc-windows-msvc -O2 -shared -DXXH_EXPORT "%~dp0..\sdk\thirdparty\xxHash\xxhash.c" -o "%~dp0..\out\python\xxhash.dll" -fuse-ld=lld
exit /b %errorlevel%
