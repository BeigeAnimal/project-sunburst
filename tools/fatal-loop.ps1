# Run-driven gap filling: run the game with scripted input, read the "invalid or unregistered function" FATAL,
# register that address in config/gapfill.toml, codegen, rebuild, repeat.
# Usage: tools/fatal-loop.ps1 -Sdk <install dir> [-Max 8] [-AutoInput START,A,A,A] [-Seconds 120]
param(
  [Parameter(Mandatory)][ValidateNotNullOrEmpty()][string]$Sdk,
  [ValidateRange(1, 100)][int]$Max = 8,
  [string]$AutoInput = "START,A,A,A,A,A",
  [ValidateRange(1, 3600)][int]$Seconds = 120
)
$ErrorActionPreference = 'Stop'
$r = Split-Path $PSScriptRoot -Parent
$b = Join-Path $r 'crackdown2\out\build\win-amd64-release'
$exe = Join-Path $b 'ProjectSunburst-Game.exe'
$rexglue = Join-Path $Sdk 'bin\rexglue.exe'
$gapfill = Join-Path $r 'crackdown2\config\gapfill.toml'
$outDir = Join-Path $r 'out'
if (-not (Test-Path -LiteralPath $rexglue -PathType Leaf)) { throw "rexglue.exe not found: $rexglue" }
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Game executable not found: $exe" }
if (-not (Test-Path -LiteralPath $gapfill -PathType Leaf)) { throw "gapfill.toml not found: $gapfill" }
New-Item -ItemType Directory -Path $outDir -Force | Out-Null

for ($i = 1; $i -le $Max; $i++) {
  if (Get-Process -Name 'ProjectSunburst-Game','crackdown2' -ErrorAction SilentlyContinue) {
    Write-Output "Project Sunburst is already running: stop"
    break
  }
  $p = Start-Process -FilePath $exe -ArgumentList '--game_data_root=..\..\..\..\game','--update_data_root=..\..\..\..\tu','--gpu_plugin=xenos',"--auto_input=$AutoInput" -WorkingDirectory $b -PassThru
  if (-not $p) { throw "Failed to start $exe" }
  $alive = $false
  try {
    $p.WaitForExit($Seconds * 1000) | Out-Null
    $alive = -not $p.HasExited
    if ($alive) {
      Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
      $p.WaitForExit(10000) | Out-Null
    }
  } finally {
    $p.Dispose()
  }
  $logDir = Join-Path $b 'logs'
  $f = if (Test-Path -LiteralPath $logDir -PathType Container) {
    Get-ChildItem -LiteralPath $logDir -File | Sort-Object LastWriteTime | Select-Object -Last 1
  } else { $null }
  if (-not $f) { Write-Output "iteration ${i}: no log file found in $logDir"; break }
  $m = Select-String -LiteralPath $f.FullName -Pattern "invalid or unregistered function at guest address (0x[0-9A-Fa-f]+)" | Select-Object -Last 1
  if (-not $m) { Write-Output "iteration ${i}: no unregistered-function FATAL (alive=$alive)"; break }
  $addr = $m.Matches[0].Groups[1].Value
  Write-Output "iteration ${i}: FATAL at $addr"
  $escaped = [regex]::Escape($addr)
  if (Select-String -LiteralPath $gapfill -Pattern "^$escaped\s*=" -Quiet) {
    Write-Output "$addr already registered; the exe is stale or the entry does not help"
    break
  }
  Add-Content -LiteralPath $gapfill -Value "$addr = {}  # run-driven: runtime FATAL 'invalid or unregistered function' (tools/fatal-loop.ps1)" -Encoding UTF8
  $cgLog = Join-Path $outDir "loop_codegen_$i.log"
  Push-Location (Join-Path $r 'crackdown2')
  try {
    & $rexglue codegen crackdown2_manifest.toml *> $cgLog
    if ($LASTEXITCODE -ne 0) { Write-Output "codegen failed ($LASTEXITCODE); see $cgLog"; break }
  } finally {
    Pop-Location
  }
  if (Select-String -LiteralPath $cgLog -Pattern "Unresolved" -Quiet) {
    Write-Output "codegen reports unresolved for $addr; stop"
    break
  }
  $buildLog = Join-Path $outDir "loop_build_$i.log"
  & cmd /c "call `"$r\build-cd2.bat`" `"$Sdk`" > `"$buildLog`" 2>&1"
  if ($LASTEXITCODE -ne 0) {
    Write-Output "build failed ($LASTEXITCODE); see $buildLog"
    break
  }
}
