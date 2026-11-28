@echo off
rem burnout-nx: opens the SD card maker (tools\sd_maker\sd_maker_gui.py): your own disc image in, the folder for the
rem Switch's SD card out. Python comes from tools\local_env.bat (PYTHON_DIR), the standard install location, or PATH.
setlocal
if exist "%~dp0local_env.bat" call "%~dp0local_env.bat"
if not defined PYTHON_DIR set "PYTHON_DIR=%LOCALAPPDATA%\Programs\Python\Python313"
set "PY=%PYTHON_DIR%\pythonw.exe"
if not exist "%PY%" set "PY=pythonw.exe"
start "" "%PY%" "%~dp0sd_maker\sd_maker_gui.py" %*
