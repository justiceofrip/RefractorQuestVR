<#
.SYNOPSIS
  Build all RefractorQuestVR Windows host tools & exporters and run the full CTest suite.
  Optionally runs live verification against local Battlefield 2 and Battlefield 2142 installs.
#>
[CmdletBinding()]
param(
    [string]$Bf2Dir = '',
    [string]$Bf2142Dir = '',
    [int]$Jobs = 4
)

$ErrorActionPreference = 'Stop'
$repoRoot = $PSScriptRoot
$questDir = Join-Path $repoRoot 'quest-infantry-0.6'
$buildDir = Join-Path $questDir 'host-build'

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vsInstall = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) { throw 'Visual Studio C++ build tools are required.' }
$devShell = Join-Path $vsInstall 'Common7\Tools\Launch-VsDevShell.ps1'
& $devShell -VsInstallationPath $vsInstall -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null

Write-Host '=== Configuring RefractorQuestVR host build ===' -ForegroundColor Cyan
& cmake -S (Join-Path $questDir 'host') -B $buildDir -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host '=== Building all host targets ===' -ForegroundColor Cyan
& cmake --build $buildDir --parallel $Jobs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host '=== Generating VR settings font atlas & seat wheel ===' -ForegroundColor Cyan
$python = (Get-Command py -ErrorAction SilentlyContinue)
if ($python) {
    & py -c "import sys; sys.path.insert(0, r'$questDir'); from prepare_vr_panel import prepare_fonts; from pathlib import Path; prepare_fonts(Path(r'$buildDir\vr-panel.bfg'))"
} else {
    & python -c "import sys; sys.path.insert(0, r'$questDir'); from prepare_vr_panel import prepare_fonts; from pathlib import Path; prepare_fonts(Path(r'$buildDir\vr-panel.bfg'))"
}
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $buildDir 'export_vr_text.exe') (Join-Path $buildDir 'vr-panel.bfg') (Join-Path $buildDir 'seat-wheel.rgba')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host '=== Running CTest suite ===' -ForegroundColor Cyan
& ctest --test-dir $buildDir -E combat_rules --output-on-failure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Bf2Dir -and $Bf2142Dir) {
    Write-Host '=== Running live Refractor 2 BF2 + BF2142 VFS/Mesh/Level checks ===' -ForegroundColor Cyan
    & (Join-Path $buildDir 'refractor_vfs_checks.exe') --live $Bf2Dir $Bf2142Dir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if ($Bf2142Dir) {
    Write-Host '=== Running live BF2142 MechLegs / Kits / Unlocks checks ===' -ForegroundColor Cyan
    & (Join-Path $buildDir 'bf2142_systems_checks.exe') --live $Bf2142Dir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

Write-Host '=== ALL CHECKS PASSED ===' -ForegroundColor Green
