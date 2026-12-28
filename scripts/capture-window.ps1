<#
.SYNOPSIS
  Launches an app, captures its main window to a PNG and closes it.

.DESCRIPTION
  For verifying UI work without taking over the machine: the app runs in the
  background and its window is captured with PrintWindow, so it works
  off-screen. Windows only. The app process is always closed afterwards.

.PARAMETER Exe
  Path to the executable to launch.

.PARAMETER Out
  Output PNG path (its folder is created when missing).

.PARAMETER WaitSeconds
  How long to let the app start and settle before capturing.

.EXAMPLE
  ./scripts/capture-window.ps1 -Exe build/out/GalahLab.exe -Out .agent/temp/lab.png
#>
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [Parameter(Mandatory = $true)][string]$Out,
  [int]$WaitSeconds = 5
)

Add-Type -AssemblyName System.Drawing

Add-Type @"
using System;
using System.Runtime.InteropServices;
public class Win32 {
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr hwnd, out RECT rect);
  public struct RECT { public int Left, Top, Right, Bottom; }
}
"@

$outPath = Join-Path (Get-Location) $Out
New-Item -ItemType Directory -Force -Path (Split-Path $outPath -Parent) | Out-Null

$process = Start-Process -FilePath $Exe -PassThru

try {
  Start-Sleep -Seconds $WaitSeconds
  $process.Refresh()
  $handle = $process.MainWindowHandle

  if ($handle -eq [IntPtr]::Zero) {
    Write-Error "no main window"
    exit 1
  }

  $rect = New-Object Win32+RECT
  [Win32]::GetWindowRect($handle, [ref]$rect) | Out-Null
  $width = $rect.Right - $rect.Left
  $height = $rect.Bottom - $rect.Top

  $bitmap = New-Object System.Drawing.Bitmap $width, $height
  $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
  $hdc = $graphics.GetHdc()
  [Win32]::PrintWindow($handle, $hdc, 2) | Out-Null
  $graphics.ReleaseHdc($hdc)
  $graphics.Dispose()
  $bitmap.Save($outPath, [System.Drawing.Imaging.ImageFormat]::Png)
  $bitmap.Dispose()

  Write-Output "captured $width x $height -> $outPath"
}
finally {
  if (-not $process.HasExited) {
    $process.Kill()
  }
}
