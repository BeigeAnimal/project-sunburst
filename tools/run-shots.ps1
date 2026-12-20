# Unattended test run: start the game with scripted input, save game-window screenshots at the given seconds,
# then close it. Usage: tools/run-shots.ps1 -AutoInput "START,A,..." -At 60,90 -Name test [-Extra "--flag=x"]
param(
  [string]$AutoInput = '',
  [Parameter(Mandatory)][int[]]$At,
  [ValidatePattern('^[A-Za-z0-9._-]+$')][string]$Name = "run",
  [string[]]$Extra = @(),
  [ValidatePattern('^[A-Za-z0-9._-]+$')][string]$Build = "win-amd64-release"
)
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot -Parent
$b = Join-Path $r "crackdown2\out\build\$Build"
$exe = Join-Path $b 'ProjectSunburst-Game.exe'
$outDir = Join-Path $r 'out'
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Game executable not found: $exe" }
New-Item -ItemType Directory -Path $outDir -Force | Out-Null
Add-Type -AssemblyName System.Drawing
if (-not ('ShotWin' -as [type])) {
  Add-Type @"
using System;using System.Runtime.InteropServices;
public class ShotWin{[DllImport("user32.dll")]public static extern bool PrintWindow(IntPtr h,IntPtr dc,uint f);[DllImport("user32.dll")]public static extern bool GetWindowRect(IntPtr h,out R r);public struct R{public int l,t,r,b;}}
"@
}
if (Get-Process -Name 'ProjectSunburst-Game','crackdown2' -ErrorAction SilentlyContinue) {
  Write-Output "Project Sunburst is already running (maybe someone is playing): not starting a test run"
  exit 1
}
$argv = @('--game_data_root=..\..\..\..\game', '--update_data_root=..\..\..\..\tu', '--gpu_plugin=xenos', "--auto_input=$AutoInput") + $Extra
$p = Start-Process -FilePath $exe -ArgumentList $argv -WorkingDirectory $b -PassThru
if (-not $p) { throw "Failed to start $exe" }
$alive = $false
try {
  $last = 0
  foreach ($t in ($At | Sort-Object)) {
    if ($t -gt $last) { Start-Sleep -Seconds ($t - $last); $last = $t }
    $p.Refresh()
    if ($p.HasExited) { Write-Output "exited before $t s (code $($p.ExitCode))"; break }
    $h = $p.MainWindowHandle
    if ($h -eq [IntPtr]::Zero) { Write-Output "no main window handle at $t s"; continue }
    $q = New-Object ShotWin+R
    if (-not [ShotWin]::GetWindowRect($h, [ref]$q)) { Write-Output "GetWindowRect failed at $t s"; continue }
    $w = $q.r - $q.l
    $ht = $q.b - $q.t
    if ($w -le 0 -or $ht -le 0) { Write-Output "invalid window size (${w}x${ht}) at $t s"; continue }
    $bmp = New-Object Drawing.Bitmap $w, $ht
    $g = [Drawing.Graphics]::FromImage($bmp)
    try {
      $dc = $g.GetHdc()
      try { [ShotWin]::PrintWindow($h, $dc, 2) | Out-Null } finally { $g.ReleaseHdc($dc) }
      $outPath = Join-Path $outDir "${Name}_$t.png"
      $bmp.Save($outPath)
      Write-Output "saved out\${Name}_$t.png"
    } finally {
      $g.Dispose()
      $bmp.Dispose()
    }
  }
  $alive = -not $p.HasExited
} finally {
  if (-not $p.HasExited) {
    Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
    $p.WaitForExit(15000) | Out-Null
  }
  $p.Dispose()
}
$logDir = Join-Path $b 'logs'
$f = if (Test-Path -LiteralPath $logDir -PathType Container) {
  Get-ChildItem -LiteralPath $logDir -File | Sort-Object LastWriteTime | Select-Object -Last 1
} else { $null }
if (-not $f) {
  Write-Output "alive=$alive log=(none)"
  exit 0
}
Write-Output "alive=$alive log=$($f.Name)"
Select-String -LiteralPath $f.FullName -Pattern "critical|FATAL|Unhandled guest" | Select-Object -First 3 | ForEach-Object {
  $_.Line.Substring(0, [Math]::Min(200, $_.Line.Length))
}
