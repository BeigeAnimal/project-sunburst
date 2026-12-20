# Pulls the latest commits from https://github.com/SolarCookies/RexLiveless into
# thirdparty/rexglue_guide (unmodified upstream submodule).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$sub = Join-Path $root 'thirdparty\rexglue_guide'
if (-not (Test-Path -LiteralPath $sub -PathType Container)) {
    throw "Submodule directory not found: $sub"
}

$dirty = (& git -C $sub status --porcelain)
if ($LASTEXITCODE -ne 0) { throw "git status failed in $sub" }
if ($dirty) {
    throw "Refusing to update dirty submodule $sub; commit or stash local changes first:`n$($dirty -join "`n")"
}

$oldRev = (& git -C $sub rev-parse --short HEAD).Trim()
if ($LASTEXITCODE -ne 0) { throw "git rev-parse failed in $sub" }
Write-Host "Fetching latest main from SolarCookies/RexLiveless (currently $oldRev)..."
& git -C $sub fetch origin main
if ($LASTEXITCODE -ne 0) { throw "git fetch failed in $sub" }
& git -C $sub checkout -B main origin/main
if ($LASTEXITCODE -ne 0) { throw "git checkout failed in $sub" }
$newRev = (& git -C $sub rev-parse --short HEAD).Trim()
if ($LASTEXITCODE -ne 0) { throw "git rev-parse failed in $sub" }

if ($oldRev -eq $newRev) {
    Write-Host "Already at latest upstream commit ($newRev)."
} else {
    Write-Host "Updated RexLiveless: $oldRev -> $newRev"
    & git -C $sub log --oneline "$oldRev..$newRev"
    if ($LASTEXITCODE -ne 0) { throw "git log failed in $sub" }
}

Write-Host "Done! Run .\build-cd2.bat to rebuild, and 'git add thirdparty/rexglue_guide' to record the submodule bump."
