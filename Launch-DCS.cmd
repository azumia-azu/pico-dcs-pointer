@echo off
setlocal
set "DCS_ROOT="
if defined PICO_DCS_ROOT set "DCS_ROOT=%PICO_DCS_ROOT%"
if defined DCS_ROOT goto validate
if exist "%~dp0DCS_ROOT.txt" set /p "DCS_ROOT="<"%~dp0DCS_ROOT.txt"
if defined DCS_ROOT goto validate
for /f "tokens=2,*" %%A in ('reg query "HKCU\Software\Valve\Steam" /v SteamPath 2^>nul ^| findstr /I /C:"SteamPath"') do set "DCS_ROOT=%%B\steamapps\common\DCS World"

:validate
if not defined DCS_ROOT goto missing_dcs
set "DCS_ROOT=%DCS_ROOT:/=\%"
if not exist "%DCS_ROOT%\bin\DCS.exe" goto missing_dcs
if not exist "%~dp0out\PicoDcsPointer-v6.dll" goto missing_layer
if not exist "%~dp0out\XR_APILAYER_PICO_DCS_pointer.json" goto missing_layer
if /I "%~1"=="--check" (
    echo DCS: "%DCS_ROOT%\bin\DCS.exe"
    echo OpenXR layer: "%~dp0out\XR_APILAYER_PICO_DCS_pointer.json"
    echo Launcher check passed. DCS was not started.
    exit /b 0
)
tasklist /FI "IMAGENAME eq DCS.exe" /NH | findstr /I /B DCS.exe >nul
if not errorlevel 1 (
    echo Close the running copy of DCS before launching PICO DCS Pointer.
    pause
    exit /b 1
)
set "XR_API_LAYER_PATH=%~dp0out"
set "XR_ENABLE_API_LAYERS=XR_APILAYER_PICO_DCS_pointer"
set "PICO_DCS_POINTER_DISABLE_IMPLICIT=1"
set "PICO_DCS_POINTER_LOG=%LOCALAPPDATA%\PicoDcsPointer.log"
set "PICO_DCS_POINTER_CALIBRATION=%LOCALAPPDATA%\PicoDcsPointer-calibration.txt"
echo Gaze pointer starts OFF. In the DCS window, press Ctrl+Alt+G to toggle.
echo Physical mouse takes priority automatically; gaze resumes after 1.25 seconds of mouse idle.
echo First use: press Ctrl+Alt+C to start five-point cockpit calibration.
echo Small offset on an existing calibration: press Ctrl+Alt+T for one-point trim.
echo Diagnostics: "%PICO_DCS_POINTER_LOG%"
start "" /D "%DCS_ROOT%" "%DCS_ROOT%\bin\DCS.exe" --force_enable_VR
exit /b %errorlevel%

:missing_dcs
echo DCS executable not found at "%DCS_ROOT%\bin\DCS.exe".
echo Create DCS_ROOT.txt beside this launcher with the full unquoted DCS folder path.
if /I not "%~1"=="--check" pause
exit /b 1

:missing_layer
echo Plugin files not found. Extract the entire ZIP and keep the out directory beside this launcher.
if /I not "%~1"=="--check" pause
exit /b 1
