@echo off
setlocal
set "SOURCE=%~dp0"
set "BUILD_OUT=%~dp0out"
if not "%~1"=="" set "BUILD_OUT=%~f1"
where cl.exe >nul 2>&1
if not errorlevel 1 (
    if defined VSCMD_ARG_TGT_ARCH if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" goto no_compiler
    goto have_compiler
)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_compiler
set "VSINSTALL="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL goto no_compiler
if not exist "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" goto no_compiler
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1

:have_compiler
call "%SOURCE%Get-OpenXR.cmd" || exit /b 1
set "XR=%SOURCE%.deps\openxr\include"
if not exist "%BUILD_OUT%\." mkdir "%BUILD_OUT%" || exit /b 1
pushd "%BUILD_OUT%" || exit /b 1
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /MT /LD /I"%XR%" /Fe"PicoDcsPointer-v6.dll" "%SOURCE%layer.cpp" "%SOURCE%mouse_activity.cpp" user32.lib advapi32.lib /link /MACHINE:X64 || goto failed
cl.exe /nologo /std:c++17 /EHsc /W4 /WX /MT /I"%XR%" /Fe"pointer_test.exe" "%SOURCE%pointer_test.cpp" /link /MACHINE:X64 || goto failed
pointer_test.exe || goto failed
copy /y "%SOURCE%manifest\XR_APILAYER_PICO_DCS_pointer.json" . >nul || goto failed
popd
exit /b 0

:failed
popd
exit /b 1

:no_compiler
echo Install Visual Studio Build Tools with MSVC x64 C++ tools and the Windows SDK,
echo or run this script from an x64 Native Tools Command Prompt for Visual Studio.
exit /b 1
