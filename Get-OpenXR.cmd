@echo off
setlocal
set "XR_CACHE=%~dp0.deps"
set "XR_VERSION=1.1.46"
set "XR_SHA256=bbbf8e0a63d7241c9186c7d52692c843151256fa9928a3e607fe1223fae0bce8"
set "XR_HEADERS=%XR_CACHE%\openxr\include\openxr"
for %%F in (openxr.h openxr_platform.h openxr_platform_defines.h openxr_loader_negotiation.h) do if not exist "%XR_HEADERS%\%%F" goto acquire
findstr /I /L /X "%XR_SHA256%" "%XR_CACHE%\openxr\.package-sha256" >nul 2>&1
if not errorlevel 1 exit /b 0

:acquire
echo Preparing pinned Khronos OpenXR SDK %XR_VERSION%...
powershell.exe -NoLogo -NoProfile -Command ^
    "$ErrorActionPreference='Stop'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12;" ^
    "$version=$env:XR_VERSION; $hash=$env:XR_SHA256; $cache=$env:XR_CACHE;" ^
    "New-Item -ItemType Directory -Force -Path $cache | Out-Null;" ^
    "$archive=Join-Path $cache ('OpenXR.Loader.'+$version+'.zip');" ^
    "if (!(Test-Path -LiteralPath $archive -PathType Leaf) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $hash) {" ^
    "    $url='https://github.com/KhronosGroup/OpenXR-SDK/releases/download/release-'+$version+'/OpenXR.Loader.'+$version+'.nupkg';" ^
    "    Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $archive;" ^
    "};" ^
    "if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $hash) { throw 'OpenXR SDK SHA-256 mismatch; refusing to extract' };" ^
    "$sdk=Join-Path $cache 'openxr'; Expand-Archive -LiteralPath $archive -DestinationPath $sdk -Force;" ^
    "foreach ($header in 'openxr.h','openxr_platform.h','openxr_platform_defines.h','openxr_loader_negotiation.h') {" ^
    "    if (!(Test-Path -LiteralPath (Join-Path $env:XR_HEADERS $header) -PathType Leaf)) { throw ('Missing SDK header: '+$header) }" ^
    "};" ^
    "Set-Content -LiteralPath (Join-Path $sdk '.package-sha256') -Value $hash -Encoding Ascii;" ^
    "Write-Output ('Verified OpenXR SDK '+$version+' (SHA-256).');"
exit /b %errorlevel%
