<#
.SYNOPSIS
  Builds the VST3 SDK validator and optionally runs it against a plugin.

.DESCRIPTION
  The validator is the VST3 SDK's command-line test host: it loads a plugin,
  processes audio at many sample rates and checks the interface, parameters and
  state transitions (including the state save/restore round-trip). It runs
  headless, so it verifies a plugin without driving a DAW.

  The SDK is vendored with iPlug2, so the build is local and one-time: the
  validator lands in build/vst3-validator (gitignored) and later runs reuse it
  incrementally. Windows only (the script configures with the VS 2022 x64
  generator).

.PARAMETER Plugin
  Plugin bundle(s) to validate after the build, for example
  build/out/BinChicken.vst3. Omitted: only build the validator.

.PARAMETER BuildDir
  Where the validator is configured and built. Defaults to
  build/vst3-validator.

.PARAMETER Config
  Build configuration. Defaults to Release.

.PARAMETER Reconfigure
  Re-run the CMake configure step even when the build directory exists.

.EXAMPLE
  ./scripts/vst3-validator.ps1 -Plugin build/out/BinChicken.vst3
#>
param(
  [string[]]$Plugin = @(),
  [string]$BuildDir = "build/vst3-validator",
  [string]$Config = "Release",
  [switch]$Reconfigure
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path $PSScriptRoot -Parent
$sdkRoot = Join-Path $repoRoot "external/iPlug2/Dependencies/IPlug/VST3_SDK"

if (-not (Test-Path (Join-Path $sdkRoot "CMakeLists.txt"))) {
  Write-Error "VST3 SDK not found at $sdkRoot (is external/iPlug2 checked out?)"
  exit 1
}

$buildRoot = Join-Path $repoRoot $BuildDir
$cache = Join-Path $buildRoot "CMakeCache.txt"

if ($Reconfigure -or -not (Test-Path $cache)) {
  cmake -S $sdkRoot -B $buildRoot -G "Visual Studio 17 2022" -A x64 `
    -DSMTG_ENABLE_VST3_PLUGIN_EXAMPLES=OFF `
    -DSMTG_ENABLE_VSTGUI_SUPPORT=OFF

  if ($LASTEXITCODE -ne 0) {
    Write-Error "configuring the validator failed"
    exit $LASTEXITCODE
  }
}

cmake --build $buildRoot --config $Config --target validator

if ($LASTEXITCODE -ne 0) {
  Write-Error "building the validator failed"
  exit $LASTEXITCODE
}

$validator = Join-Path $buildRoot "bin/$Config/validator.exe"

if ($Plugin.Count -eq 0) {
  Write-Output "validator: $validator"
  exit 0
}

$failed = 0

foreach ($path in $Plugin) {
  $resolved = Join-Path (Get-Location) $path

  if (-not (Test-Path $resolved)) {
    Write-Error "plugin not found: $path"
    $failed = 1
    continue
  }

  Write-Output "validating $path"
  & $validator $resolved

  if ($LASTEXITCODE -ne 0) {
    $failed = 1
  }
}

exit $failed
