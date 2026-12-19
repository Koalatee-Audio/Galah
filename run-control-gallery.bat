@echo off
rem Builds and starts the Galah control gallery from this checkout.
setlocal
cd /d "%~dp0"

if not exist "build\CMakeCache.txt" (
  cmake --preset windows-x64
  if errorlevel 1 exit /b 1
)

cmake --build build --config Release --target ControlGallery-app
if errorlevel 1 exit /b 1

if not exist "build\out\ControlGallery.exe" (
  echo ControlGallery.exe was not produced.
  exit /b 1
)

start "" "build\out\ControlGallery.exe"
