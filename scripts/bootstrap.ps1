<#
.SYNOPSIS
    Validates Windows 11 workstation prerequisites for building Klyro without modifying system state.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"
$failures = [System.Collections.Generic.List[string]]::new()

function Write-Check {
    param([string]$Name, [bool]$Ok, [string]$Detail)
    $status = if ($Ok) { "[PASS]" } else { "[FAIL]" }
    $color = if ($Ok) { "Green" } else { "Red" }
    Write-Host "$status $Name - $Detail" -ForegroundColor $color
    if (-not $Ok) {
        $failures.Add("$Name : $Detail")
    }
}

Write-Host "Klyro Workstation Prerequisite Check (non-destructive)" -ForegroundColor Cyan
Write-Host "======================================================" -ForegroundColor Cyan

# 1. Windows 11 x64
$os = Get-CimInstance Win32_OperatingSystem
$build = [int]$os.BuildNumber
$isWin11 = ($build -ge 22000) -and ($os.OSArchitecture -match "64")
Write-Check "Windows 11 x64" $isWin11 "$($os.Caption) (Build $build, $($os.OSArchitecture))"

# 2. Visual Studio & MSBuild
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuildPath = $null
$vsPath = $null
if (Test-Path $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
    if ($vsPath) {
        $candidate = Join-Path $vsPath "MSBuild\Current\Bin\amd64\MSBuild.exe"
        if (Test-Path $candidate) { $msbuildPath = $candidate }
    }
}
Write-Check "Visual Studio + MSBuild (x64)" ([bool]$msbuildPath) $(if ($msbuildPath) { $msbuildPath } else { "Install Visual Studio 2022/2026 with 'Desktop development with C++'" })

# 3. MSVC toolset (v145 for VS 2026 or v143 for VS 2022)
$toolsetFound = $null
if ($vsPath) {
    $toolsetCandidates = @(
        @{ Name = "v145"; Path = (Join-Path $vsPath "MSBuild\Microsoft\VC\v180\Application Type\Windows Store\10.0\Platforms\x64\PlatformToolsets\v145") },
        @{ Name = "v143"; Path = (Join-Path $vsPath "MSBuild\Microsoft\VC\v170\Application Type\Windows Store\10.0\Platforms\x64\PlatformToolsets\v143") }
    )
    foreach ($c in $toolsetCandidates) {
        if (Test-Path $c.Path) { $toolsetFound = $c.Name; break }
    }
}
Write-Check "MSVC x64 WinUI Toolset (v145/v143)" ([bool]$toolsetFound) $(if ($toolsetFound) { "$toolsetFound available in $vsPath" } else { "Install 'Desktop development with C++' + 'Windows application development' C++ build tools in Visual Studio Installer" })

# 4. Windows 11 SDK (10.0.22621.0+)
$sdkRoot = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
$sdkFound = (Test-Path (Join-Path $sdkRoot "10.0.22621.0"))
Write-Check "Windows 11 SDK 10.0.22621.0" $sdkFound $(if ($sdkFound) { Join-Path $sdkRoot "10.0.22621.0" } else { "Install Windows 11 SDK (10.0.22621.0) via Visual Studio Installer" })

# 5. Evergreen WebView2 Runtime
$wv2Version = $null
foreach ($regPath in @(
    "HKLM:\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}",
    "HKCU:\Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
)) {
    if (Test-Path $regPath) {
        $wv2Version = (Get-ItemProperty $regPath).pv
        if ($wv2Version) { break }
    }
}
Write-Check "Microsoft Edge WebView2 Runtime" ([bool]$wv2Version) $(if ($wv2Version) { "v$wv2Version" } else { "Install Microsoft Edge WebView2 Evergreen Runtime" })

# 6. Node.js LTS & npm
$nodeCmd = Get-Command node -ErrorAction SilentlyContinue
$nodeVer = if ($nodeCmd) { (& node -v).Trim() } else { $null }
$nodeOk = $false
if ($nodeVer -match "^v(\d+)\.") {
    $nodeOk = ([int]$Matches[1] -ge 20)
}
Write-Check "Node.js (>= 20 LTS)" $nodeOk $(if ($nodeVer) { $nodeVer } else { "Install Node.js LTS" })

$npmCmd = Get-Command npm -ErrorAction SilentlyContinue
$npmVer = if ($npmCmd) { (& npm -v).Trim() } else { $null }
Write-Check "npm" ([bool]$npmVer) $(if ($npmVer) { "v$npmVer" } else { "Missing npm from Node.js installation" })

# 7. Git (informational)
$gitCmd = Get-Command git -ErrorAction SilentlyContinue
Write-Check "Git" ([bool]$gitCmd) $(if ($gitCmd) { (& git --version).Trim() } else { "Install Git for Windows" })

if ($failures.Count -gt 0) {
    Write-Host ""
    Write-Host "Prerequisite check failed with $($failures.Count) issue(s)." -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "All Milestone 0 prerequisites verified." -ForegroundColor Green
exit 0
