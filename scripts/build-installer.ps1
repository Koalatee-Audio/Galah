<#
.SYNOPSIS
  Builds the GalahLab and GalahStudio standalone apps and packages them into a
  Windows installer with Inno Setup.

.DESCRIPTION
  The resulting installer is written to build\installer\Galah-Setup-<version>.exe.
  Both tools are selectable components (both selected by default).

.PARAMETER Version
  Installer version. Defaults to the VERSION in the root CMakeLists.txt.

.PARAMETER SkipBuild
  Reuse the existing build\out\GalahLab.exe and GalahStudio.exe.

.PARAMETER Iscc
  Optional path to Inno Setup's ISCC.exe. Otherwise the script checks PATH and
  the usual Program Files locations (Inno Setup 7 and 6).

.EXAMPLE
  ./scripts/build-installer.ps1
#>
param(
  [string]$Version = "",
  [switch]$SkipBuild,
  [string]$Iscc = ""
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

if (-not $Version) {
  $cmakeText = Get-Content (Join-Path $repo 'CMakeLists.txt') -Raw
  if ($cmakeText -match 'project\(Galah\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
    $Version = $Matches[1]
  } else {
    throw 'Could not read the project version from CMakeLists.txt; pass -Version.'
  }
}

$buildDir = Join-Path $repo 'build'
$outDir = Join-Path $buildDir 'out'
$installerDir = Join-Path $buildDir 'installer'
$iss = Join-Path $repo 'installer\Galah.iss'

if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) {
  & cmake --preset windows-x64
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if (-not $SkipBuild) {
  # Build targets sequentially: format targets share intermediate libraries in
  # the same build tree, and concurrent MSBuild invocations can collide.
  foreach ($target in @('GalahLab-app', 'GalahStudio-app')) {
    & cmake --build $buildDir --config Release --target $target
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }
}

foreach ($exe in @('GalahLab.exe', 'GalahStudio.exe')) {
  if (-not (Test-Path (Join-Path $outDir $exe))) {
    throw "Missing $exe in $outDir; build $exe's app target first."
  }
}

if (-not $Iscc) {
  $candidates = @()
  $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
  if ($cmd) { $candidates += $cmd.Source }
  $candidates += @(
    'C:\Program Files\Inno Setup 7\ISCC.exe',
    'C:\Program Files (x86)\Inno Setup 6\ISCC.exe',
    'C:\Program Files\Inno Setup 6\ISCC.exe',
    'C:\Program Files (x86)\Inno Setup 5\ISCC.exe'
  )
  foreach ($candidate in $candidates) {
    if (Test-Path $candidate) {
      $Iscc = $candidate
      break
    }
  }
}

if (-not $Iscc) {
  throw 'Inno Setup compiler (ISCC.exe) not found. Install Inno Setup or pass -Iscc.'
}

New-Item -ItemType Directory -Force -Path $installerDir | Out-Null

& $Iscc `
  "/DAppVersion=$Version" `
  "/DSourceDir=$outDir" `
  "/DOutputDir=$installerDir" `
  "/DRepoRoot=$repo" `
  $iss
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$setup = Join-Path $installerDir "Galah-Setup-$Version.exe"
if (-not (Test-Path $setup)) {
  throw "Installer was not produced at $setup"
}

Write-Output "Installer: $setup"
