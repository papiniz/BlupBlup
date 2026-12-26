@echo off
setlocal EnableExtensions DisableDelayedExpansion
title BlupBlup (openVaim fork)
set "CHECK_ONLY="
if /i "%~1"=="--check" set "CHECK_ONLY=1"
set "SOURCE=%~dp0"
pushd "%SOURCE%app" || goto :wrongfolder
set "ELECTRON_RUN_AS_NODE="
set "ELECTRON_NO_ATTACH_CONSOLE="
set "AIM_FRAME_LOG=0"
set "ELECTRON=node_modules\electron\dist\electron.exe"
if not exist "main.js" goto :incomplete
if not exist "package-lock.json" goto :incomplete
if not exist "..\scripts\build-scenarios.mjs" goto :incomplete
if not exist "..\base\aim\__self__" goto :incomplete
if not exist "site\local\native-game-bridge.mjs" goto :incomplete
where node.exe >nul 2>&1 || goto :neednode
node -e "process.exit(Number(process.versions.node.split('.')[0]) >= 20 ? 0 : 1)" || goto :neednode

if not exist "node_modules\electron\install.js" goto :install
node -e "process.exit(require('./node_modules/electron/package.json').version === require('./package-lock.json').packages['node_modules/electron'].version ? 0 : 1)" >nul 2>&1
if not errorlevel 1 goto :runtime
:install
where npm.cmd >nul 2>&1 || goto :neednode
if exist "node_modules\" (
    call npm.cmd install --no-save --ignore-scripts --include=dev --prefer-offline --no-audit --no-fund
) else (
    call npm.cmd ci --ignore-scripts --include=dev --prefer-offline --no-audit --no-fund
)
if errorlevel 1 goto :failed
node "node_modules\electron\install.js" || goto :failed
:runtime
if not exist "%ELECTRON%" node "node_modules\electron\install.js"
if not exist "%ELECTRON%" goto :noelectron
node "..\scripts\build-scenarios.mjs" || goto :failed

if not defined AIM_NATIVE_EXE set "AIM_NATIVE_EXE=%SOURCE%native\build\release\apps\client\aimval-engine.exe"
if not defined AIM_NATIVE_ROOT if exist "%SOURCE%native\assets-local\content\maps\ascent.pack" set "AIM_NATIVE_ROOT=%SOURCE%native"
if not defined AIM_NATIVE_ROOT if exist "%SOURCE%..\native-push\assets-local\content\maps\ascent.pack" set "AIM_NATIVE_ROOT=%SOURCE%..\native-push"
if not defined AIM_NATIVE_ROOT if exist "%SOURCE%..\openVaim-newengine\openVaim-tester\native-push\assets-local\content\maps\ascent.pack" set "AIM_NATIVE_ROOT=%SOURCE%..\openVaim-newengine\openVaim-tester\native-push"
if not defined AIM_NATIVE_ROOT if exist "%LOCALAPPDATA%\Programs\openVaim\resources\native\assets-local\content\maps\ascent.pack" set "AIM_NATIVE_ROOT=%LOCALAPPDATA%\Programs\openVaim\resources\native"
set "ROUNDS=ready"
if not exist "%AIM_NATIVE_EXE%" set "ROUNDS=missing native build"
if not defined AIM_NATIVE_ROOT set "ROUNDS=missing native asset packs"
if defined AIM_NATIVE_ROOT if not exist "%AIM_NATIVE_ROOT%\assets-local\content\maps\ascent.pack" set "ROUNDS=missing native map packs"
if defined AIM_NATIVE_ROOT if not exist "%AIM_NATIVE_ROOT%\assets-local\content\viewmodels\default-vandal.pack" set "ROUNDS=missing native viewmodel packs"
echo BlupBlup Native Engine - %ROUNDS%
if defined CHECK_ONLY goto :check
start "BlupBlup" "%ELECTRON%" .
if errorlevel 1 goto :failed
popd
exit /b 0
:check
echo BlupBlup launch checks passed.
popd
exit /b 0
:wrongfolder
echo Run Start BlupBlup.bat from the repository root.
exit /b 1
:incomplete
echo Missing required app files.
popd
exit /b 1
:neednode
echo Node.js 20+ is required.
popd
exit /b 1
:noelectron
echo Electron binary not found.
popd
exit /b 1
:failed
popd
exit /b 1
