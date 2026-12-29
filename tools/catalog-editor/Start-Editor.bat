@echo off
cd /d "%~dp0"
where node >nul 2>nul
if errorlevel 1 (
  echo Node.js bulunamadi. Lutfen Node.js kurun.
  pause
  exit /b 1
)
node server.mjs --open
