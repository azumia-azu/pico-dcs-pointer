@echo off
setlocal
set "LAYER_KEY=HKCU\Software\Khronos\OpenXR\1\ApiLayers\Implicit"
set "LAYER_DIR=%LOCALAPPDATA%\PicoDcsPointer"
set "LAYER_JSON=XR_APILAYER_PICO_DCS_pointer.json"
set "LAYER_DLL=PicoDcsPointer-v6.dll"
if not defined LOCALAPPDATA goto failed
if not exist "%~dp0out\%LAYER_JSON%" goto missing
if not exist "%~dp0out\%LAYER_DLL%" goto missing
if /I "%~1"=="--check" (
    echo Would install into "%LAYER_DIR%".
    echo Would register "%LAYER_JSON%" in "%LAYER_KEY%" for the current user.
    echo Check only: no files or registry values were written.
    exit /b 0
)
tasklist /FI "IMAGENAME eq DCS.exe" /NH | findstr /I /B DCS.exe >nul
if not errorlevel 1 (
    echo Close DCS normally before installing the layer.
    pause
    exit /b 1
)
if not exist "%LAYER_DIR%\." mkdir "%LAYER_DIR%" || goto failed
if exist "%LAYER_DIR%\%LAYER_DLL%" (
    fc /b "%~dp0out\%LAYER_DLL%" "%LAYER_DIR%\%LAYER_DLL%" >nul
    if errorlevel 1 copy /y "%~dp0out\%LAYER_DLL%" "%LAYER_DIR%\%LAYER_DLL%" >nul || goto failed
) else (
    copy "%~dp0out\%LAYER_DLL%" "%LAYER_DIR%\%LAYER_DLL%" >nul || goto failed
)
copy /y "%~dp0out\%LAYER_JSON%" "%LAYER_DIR%\%LAYER_JSON%" >nul || goto failed
reg add "%LAYER_KEY%" /v "%LAYER_DIR%\%LAYER_JSON%" /t REG_DWORD /d 0 /f /reg:64 >nul || goto failed
echo Installed for this Windows user. Start DCS normally from Steam, not as administrator.
echo In DCS, press Ctrl+Alt+G to turn the gaze pointer on. Existing calibration was kept.
pause
exit /b 0

:missing
echo Plugin files missing. Extract the whole ZIP before running Install.cmd.
if /I not "%~1"=="--check" pause
exit /b 1

:failed
echo Installation failed. No DCS files were modified. You can still use Launch-DCS.cmd.
if /I not "%~1"=="--check" pause
exit /b 1
