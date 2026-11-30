<#
.SYNOPSIS
    Runs Klyro frontend tests, native C++20 unit tests, and live WinUI 3 + WebView2 bridge self-test.
#>
[CmdletBinding()]
param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug",
    [switch]$SkipLiveBridgeTest
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$frontendDir = Join-Path $repoRoot "src\frontend"
$coreTestsExe = Join-Path $repoRoot "bin\x64\$Configuration\Klyro.Core.Tests\Klyro.Core.Tests.exe"
$uiExe = Join-Path $repoRoot "bin\x64\$Configuration\Klyro.UI\Klyro.UI.exe"

Write-Host "=== [1/3] Frontend TypeScript & Vitest contract tests ===" -ForegroundColor Cyan
Push-Location $frontendDir
try {
    & npm run typecheck
    if ($LASTEXITCODE -ne 0) { throw "Frontend typecheck failed." }

    & npm test
    if ($LASTEXITCODE -ne 0) { throw "Vitest suite failed." }
} finally {
    Pop-Location
}

Write-Host "=== [2/3] Native C++20 unit & protocol contract tests ===" -ForegroundColor Cyan
if (-not (Test-Path $coreTestsExe)) {
    throw "Native test binary missing: $coreTestsExe. Run .\scripts\build.ps1 -Configuration $Configuration first."
}
& $coreTestsExe
if ($LASTEXITCODE -ne 0) {
    throw "Klyro.Core.Tests failed with exit code $LASTEXITCODE."
}

if (-not $SkipLiveBridgeTest) {
    Write-Host "=== [3/3] Live WinUI 3 + WebView2 offline local-UI round-trip self-test ===" -ForegroundColor Cyan
    if (-not (Test-Path $uiExe)) {
        throw "UI executable missing: $uiExe. Run .\scripts\build.ps1 -Configuration $Configuration first."
    }

    $runId = [Guid]::NewGuid().ToString("N")
    $reportPath = Join-Path $env:TEMP ("klyro-m0-selftest-" + $runId + ".json")
    $profileDir = Join-Path $env:TEMP ("klyro-wv2-selftest-" + $runId)
    try {
        $proc = Start-Process -FilePath $uiExe `
            -ArgumentList @("--self-test-bridge", "--self-test-report", $reportPath, "--self-test-profile", $profileDir) `
            -PassThru
        $exited = $proc.WaitForExit(30000)
        if (-not $exited) {
            try { $proc.Kill() } catch {}
            throw "Klyro.UI --self-test-bridge timed out after 30 seconds."
        }
        if ($proc.ExitCode -ne 0) {
            $detail = if (Test-Path $reportPath) { Get-Content $reportPath -Raw } else { "No report written." }
            throw "Klyro.UI --self-test-bridge exited with code $($proc.ExitCode). Report: $detail"
        }
        if (-not (Test-Path $reportPath)) {
            throw "Klyro.UI exited 0 but did not produce self-test report at $reportPath."
        }

        $report = Get-Content $reportPath -Raw | ConvertFrom-Json
        Write-Host ("Self-test report: " + ($report | ConvertTo-Json -Compress)) -ForegroundColor Gray
        if (-not ($report.passed -and $report.nonceMatched -and $report.offlineOriginVerified)) {
            throw "Self-test assertions failed: $($report | ConvertTo-Json -Compress)"
        }
        Write-Host "Live WinUI 3 + WebView2 offline round-trip PASSED (PID $($report.nativeProcessId), OS $($report.osBuild))." -ForegroundColor Green
    } finally {
        if (Test-Path $reportPath) {
            Remove-Item -Path $reportPath -Force -ErrorAction SilentlyContinue
        }
        if (Test-Path $profileDir) {
            Start-Sleep -Milliseconds 300
            Remove-Item -Path $profileDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
}

Write-Host "All Milestone 0 test gates PASSED ($Configuration|x64)." -ForegroundColor Green
exit 0
