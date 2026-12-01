# Pulls the latest commits from https://github.com/SolarCookies/RexLiveless into
# thirdparty/rexglue_guide (unmodified upstream submodule).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sub = Join-Path $root 'thirdparty\rexglue_guide'

$oldRev = (git -C $sub rev-parse --short HEAD).Trim()
Write-Host "Fetching latest main from SolarCookies/RexLiveless (currently $oldRev)..."
git -C $sub fetch origin main
git -C $sub checkout -B main origin/main
$newRev = (git -C $sub rev-parse --short HEAD).Trim()

if ($oldRev -eq $newRev) {
    Write-Host "Already at latest upstream commit ($newRev)."
} else {
    Write-Host "Updated RexLiveless: $oldRev -> $newRev"
    git -C $sub log --oneline "$oldRev..$newRev"
}

Write-Host "Done! Run .\build-cd2.bat to rebuild, and 'git add thirdparty/rexglue_guide' to record the submodule bump."
