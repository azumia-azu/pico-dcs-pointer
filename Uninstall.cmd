@echo off
setlocal
set "LAYER_KEY=HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit"
set "MANIFEST=%LOCALAPPDATA%\PicoDcsPointer\XR_APILAYER_PICO_DCS_pointer.json"
if not defined LOCALAPPDATA exit /b 1
if /I "%~1"=="--check" (
    echo Would remove only the value "%MANIFEST%" from "%LAYER_KEY%".
    echo Check only: no changes were made.
    exit /b 0
)
reg query "%LAYER_KEY%" /v "%MANIFEST%" /reg:64 >nul 2>&1
if errorlevel 1 (
    echo No PICO DCS Pointer registration found for this Windows user.
    pause
    exit /b 0
)
reg delete "%LAYER_KEY%" /v "%MANIFEST%" /f /reg:64 >nul || goto failed
echo Automatic loading disabled. Restart DCS if it is running.
echo Your calibration and the copied plugin files were kept.
pause
exit /b 0

:failed
echo The registration could not be removed.
pause
exit /b 1
