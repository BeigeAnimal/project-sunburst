param(
  [Parameter(Mandatory)][int]$Id,
  [Parameter(Mandatory)][ValidateNotNullOrEmpty()][string]$Out
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
if (-not ('ShotWin' -as [type])) {
  Add-Type @"
using System;using System.Runtime.InteropServices;
public class ShotWin{[DllImport("user32.dll")]public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f);[DllImport("user32.dll")]public static extern bool GetWindowRect(IntPtr h,out R r);public struct R{public int l,t,r,b;}}
"@
}
$p = Get-Process -Id $Id -ErrorAction SilentlyContinue
if (-not $p) { Write-Output "not running"; exit 1 }
$h = $p.MainWindowHandle
if ($h -eq [IntPtr]::Zero) { throw "Process $Id has no main window handle" }
$q = New-Object ShotWin+R
if (-not [ShotWin]::GetWindowRect($h, [ref]$q)) { throw "GetWindowRect failed for process $Id" }
$w = $q.r - $q.l
$ht = $q.b - $q.t
if ($w -le 0 -or $ht -le 0) { throw "Invalid window size (${w}x${ht}) for process $Id" }
$parent = Split-Path -Parent $Out
if ($parent) { New-Item -ItemType Directory -Path $parent -Force | Out-Null }
$bmp = New-Object Drawing.Bitmap $w, $ht
$gr = [Drawing.Graphics]::FromImage($bmp)
try {
  $dc = $gr.GetHdc()
  try { [ShotWin]::PrintWindow($h, $dc, 2) | Out-Null } finally { $gr.ReleaseHdc($dc) }
  $bmp.Save($Out)
  Write-Output "saved $Out"
} finally {
  $gr.Dispose()
  $bmp.Dispose()
}
