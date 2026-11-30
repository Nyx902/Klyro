<#
.SYNOPSIS
    Builds Klyro frontend (Vite + React + TypeScript) and native Windows 11 x64 solution (MSBuild).
#>
[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    [switch]$SkipFrontend,
    [switch]$SkipNative
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$frontendDir = Join-Path $repoRoot "src\frontend"
$frontendDist = Join-Path $frontendDir "dist"
$solutionPath = Join-Path $repoRoot "Klyro.sln"
$uiOutputDir = Join-Path $repoRoot "bin\x64\$Configuration\Klyro.UI"
$stagedFrontendDir = Join-Path $uiOutputDir "frontend-dist"

function Find-MSBuild {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "vswhere.exe not found. Run .\scripts\bootstrap.ps1 to inspect missing Visual Studio tools."
    }
    $vsPath = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
    if (-not $vsPath) {
        throw "No Visual Studio installation with MSBuild found."
    }
    $msbuild = Join-Path $vsPath "MSBuild\Current\Bin\amd64\MSBuild.exe"
    if (-not (Test-Path $msbuild)) {
        throw "MSBuild.exe not found at expected path: $msbuild"
    }
    return $msbuild
}

if (-not $SkipFrontend) {
    Write-Host "=== [1/3] Building local React + TypeScript frontend ===" -ForegroundColor Cyan
    Push-Location $frontendDir
    try {
        if (-not (Test-Path "node_modules")) {
            if (Test-Path "package-lock.json") {
                & npm ci
            } else {
                & npm install
            }
            if ($LASTEXITCODE -ne 0) { throw "npm dependency installation failed (exit $LASTEXITCODE)." }
        }
        & npm run typecheck
        if ($LASTEXITCODE -ne 0) { throw "TypeScript typecheck failed (exit $LASTEXITCODE)." }

        & npm run build
        if ($LASTEXITCODE -ne 0) { throw "Vite frontend build failed (exit $LASTEXITCODE)." }
    } finally {
        Pop-Location
    }
}

if (-not $SkipNative) {
    Write-Host "=== [2/3] Building native C++20 + WinUI 3 solution ($Configuration|x64) ===" -ForegroundColor Cyan
    $msbuild = Find-MSBuild
    Write-Host "Using MSBuild: $msbuild"
    & $msbuild $solutionPath /restore /p:Configuration=$Configuration /p:Platform=x64 /m /nologo /v:minimal
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed for Klyro.sln ($Configuration|x64) with exit code $LASTEXITCODE."
    }
}

if ((-not $SkipFrontend) -and (Test-Path $frontendDist)) {
    Write-Host "=== [3/3] Staging local frontend assets alongside Klyro.UI.exe ===" -ForegroundColor Cyan
    if (-not (Test-Path $uiOutputDir)) {
        New-Item -ItemType Directory -Path $uiOutputDir -Force | Out-Null
    }
    if (Test-Path $stagedFrontendDir) {
        Remove-Item -Path $stagedFrontendDir -Recurse -Force
    }
    Copy-Item -Path $frontendDist -Destination $stagedFrontendDir -Recurse -Force
    $indexFile = Join-Path $stagedFrontendDir "index.html"
    if (-not (Test-Path $indexFile)) {
        throw "Expected staged frontend entry point missing: $indexFile"
    }
    Write-Host "Staged offline frontend assets to: $stagedFrontendDir" -ForegroundColor Green
}

Write-Host "Build succeeded ($Configuration|x64)." -ForegroundColor Green
exit 0
