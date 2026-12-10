@echo off
setlocal
set "BUNDLE=PicoDcsPointer-1.1.0-win-x64"
set "DIST=%~dp0dist"
set "ZIP=%DIST%\%BUNDLE%.zip"
if exist "%ZIP%" goto exists
if exist "%ZIP%.sha256" goto exists
set "WORK=%TEMP%\%BUNDLE%-build-%RANDOM%-%RANDOM%"
if exist "%WORK%\." exit /b 1
mkdir "%WORK%\%BUNDLE%\out" || goto failed
if not exist "%DIST%\." mkdir "%DIST%" || goto failed
call "%~dp0build.cmd" "%WORK%\build" || goto failed
copy "%WORK%\build\PicoDcsPointer-v6.dll" "%WORK%\%BUNDLE%\out\" >nul || goto failed
copy "%WORK%\build\XR_APILAYER_PICO_DCS_pointer.json" "%WORK%\%BUNDLE%\out\" >nul || goto failed
copy "%~dp0Launch-DCS.cmd" "%WORK%\%BUNDLE%\" >nul || goto failed
copy "%~dp0Install.cmd" "%WORK%\%BUNDLE%\" >nul || goto failed
copy "%~dp0Uninstall.cmd" "%WORK%\%BUNDLE%\" >nul || goto failed
copy "%~dp0README.md" "%WORK%\%BUNDLE%\" >nul || goto failed
copy "%~dp0THIRD-PARTY-NOTICES.txt" "%WORK%\%BUNDLE%\" >nul || goto failed
powershell.exe -NoLogo -NoProfile -Command "$ErrorActionPreference='Stop'; $root=Join-Path $env:WORK $env:BUNDLE; Compress-Archive -LiteralPath $root -DestinationPath $env:ZIP; $hash=Get-FileHash -Algorithm SHA256 -LiteralPath $env:ZIP; ('{0}  {1}' -f $hash.Hash.ToLowerInvariant(),[IO.Path]::GetFileName($env:ZIP)) | Set-Content -LiteralPath ($env:ZIP+'.sha256') -Encoding Ascii" || goto failed
rmdir /s /q "%WORK%" || goto failed
echo Packaged "%ZIP%" and SHA-256 checksum.
exit /b 0

:exists
echo Versioned artifact already exists. Move it out of dist before rebuilding this version.
exit /b 1

:failed
echo Packaging failed. Build staging, if created, is at "%WORK%".
exit /b 1
