@echo off
rem burnout-nx: opens the SD card maker (tools\sd_maker\sd_maker_gui.py): your own disc image in, the folder for the
rem Switch's SD card out. Works from any folder and from paths with spaces: everything is found from this file's place.
rem Python: tools\local_env.bat (PYTHON_DIR) when a checkout has one, then the py launcher, then pythonw on PATH.
setlocal
set "GUI=%~dp0sd_maker\sd_maker_gui.py"
if exist "%~dp0local_env.bat" call "%~dp0local_env.bat"
if defined PYTHON_DIR if exist "%PYTHON_DIR%\pythonw.exe" (
  start "" "%PYTHON_DIR%\pythonw.exe" "%GUI%" %*
  exit /b 0
)
where pyw >nul 2>nul && (
  start "" pyw -3 "%GUI%" %*
  exit /b 0
)
where pythonw >nul 2>nul && (
  start "" pythonw "%GUI%" %*
  exit /b 0
)
if exist "%LOCALAPPDATA%\Programs\Python\Python313\pythonw.exe" (
  start "" "%LOCALAPPDATA%\Programs\Python\Python313\pythonw.exe" "%GUI%" %*
  exit /b 0
)
echo Python 3 was not found.
echo Install Python 3.10 or newer from python.org with its default options, then run this again.
pause
exit /b 1
