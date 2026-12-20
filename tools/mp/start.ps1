# Starts one of two local multiplayer test instances (out/mp/A or out/mp/B) on this PC, as Crackdown 1's
# tools/coop/start-live.ps1 did: separate user data + profile XUID, --net_mode=direct with fixed port offsets
# (A 20000, B 21000) and each other as peer. Prints the process id. Extra args go to the game.
# Usage: tools/mp/start.ps1 -Role A [-Extra "--auto_input=START,A --auto_input_delay_s=14"]
param(
  [ValidateSet('A', 'B')][string]$Role = 'A',
  [string]$Extra = '',
  [ValidatePattern('^[A-Za-z0-9._-]+$')][string]$Build = 'win-amd64-release'
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$dir = Join-Path $repo "out\mp\$Role"
$exe = Join-Path $repo "crackdown2\out\build\$Build\ProjectSunburst-Game.exe"
if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Game executable not found: $exe" }
$xuid = if ($Role -eq 'A') { 'B100000000000001' } else { 'B100000000000002' }
New-Item -ItemType Directory -Force -Path "$dir\user" | Out-Null
if (-not (Test-Path -LiteralPath "$dir\user\$xuid")) {
  # First run: copy the user's data (DLC, saves) and give this instance its own profile.
  $src = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'crackdown2'
  foreach ($sub in '0000000000000000', 'achievements') {
    $srcPath = Join-Path $src $sub
    if (Test-Path -LiteralPath $srcPath) {
      Copy-Item -LiteralPath $srcPath -Destination (Join-Path $dir 'user') -Recurse -Force
    }
  }
  $profileSrc = Join-Path $src 'B13EBABEBABEBABE'
  if (-not (Test-Path -LiteralPath $profileSrc)) { throw "Source profile not found: $profileSrc" }
  Copy-Item -LiteralPath $profileSrc -Destination (Join-Path $dir "user\$xuid") -Recurse -Force
}
$offset = if ($Role -eq 'A') { 20000 } else { 21000 }
$peer = if ($Role -eq 'A') { '127.0.0.1:22001' } else { '127.0.0.1:21001' }
$log = Join-Path $dir "$(Get-Date -Format 'yyyyMMdd-HHmmss').log"
$argv = @("--game_data_root=`"$repo\game`"", "--update_data_root=`"$repo\tu`"",
  "--user_data_root=`"$dir\user`"", "--cache_root=`"$dir\user\cache`"", "--log_file=`"$log`"",
  '--net_mode=direct', '--net_bind_ip=127.0.0.1', "--net_port_offset=$offset", "--net_peer_endpoints=$peer",
  "--net_instance_id=$Role", "--coop_profile_xuid=$([Convert]::ToUInt64($xuid, 16))", "--coop_profile_name=Agent$Role",
  '--fullscreen=false', '--window_width=960', '--window_height=540', '--log_flush_interval=1') +
  ($Extra -split ' ' | Where-Object { $_ })
$p = Start-Process -FilePath $exe -ArgumentList $argv -WorkingDirectory (Split-Path $exe) -PassThru
if (-not $p) { throw "Failed to start $exe" }
$p.Id
