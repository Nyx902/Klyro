[CmdletBinding()]
param(
    [string]$Version = "1.0.0-rc.1",
    [switch]$SkipBuildAndTests
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$ReleaseDir = Join-Path $RepoRoot "bin\x64\Release\Klyro.UI"
$DistDir = Join-Path $RepoRoot "dist"
$StageDir = Join-Path $DistDir "stage-Klyro-$Version-win-x64"
$ArchiveName = "Klyro-$Version-win-x64.zip"
$ArchivePath = Join-Path $DistDir $ArchiveName
$ManifestPath = Join-Path $DistDir "Klyro-$Version-manifest.json"

if (-not $SkipBuildAndTests) {
    Write-Host "=== [1/4] Building Release|x64 ===" -ForegroundColor Cyan
    & (Join-Path $PSScriptRoot "build.ps1") -Configuration Release
    if ($LASTEXITCODE -ne 0) { throw "Release build failed." }

    Write-Host "=== [2/4] Running Release|x64 Test Suite ===" -ForegroundColor Cyan
    & (Join-Path $PSScriptRoot "test.ps1") -Configuration Release
    if ($LASTEXITCODE -ne 0) { throw "Release tests failed." }
}

Write-Host "=== [3/4] Staging Self-Contained Private Release Bundle ===" -ForegroundColor Cyan
if (-not (Test-Path (Join-Path $ReleaseDir "Klyro.UI.exe"))) {
    throw "Missing Release binary at $ReleaseDir\Klyro.UI.exe"
}

if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
if (Test-Path $ArchivePath) { Remove-Item -Force $ArchivePath }
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null

# Copy runtime payload while excluding debug symbols and linker intermediates.
$ExcludedExt = @(".pdb", ".exp", ".lib", ".ipdb", ".iobj", ".ilk", ".recipe")
Get-ChildItem -Path $ReleaseDir -Force | ForEach-Object {
    if ($_.PSIsContainer) {
        Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Recurse -Force
    } elseif ($ExcludedExt -notcontains $_.Extension.ToLowerInvariant()) {
        Copy-Item -Path $_.FullName -Destination (Join-Path $StageDir $_.Name) -Force
    }
}
Copy-Item -Path (Join-Path $PSScriptRoot "install-local.ps1") -Destination (Join-Path $StageDir "install-local.ps1") -Force

Compress-Archive -Path (Join-Path $StageDir "*") -DestinationPath $ArchivePath -CompressionLevel Optimal
$Hash = (Get-FileHash -Path $ArchivePath -Algorithm SHA256).Hash.ToLowerInvariant()
$SizeBytes = (Get-Item $ArchivePath).Length

$Manifest = [ordered]@{
    version             = $Version
    publishedAtUtc      = (Get-Date).ToUniversalTime().ToString("yyyy-MM-ddTHH:mm:ssZ")
    archiveFile         = $ArchiveName
    sizeBytes           = $SizeBytes
    sha256              = $Hash
    deploymentMode      = "unpackaged-self-contained"
    targetOs            = "Windows 11 x64"
    privateClosedSource = $true
    autoInstall         = $false
}
$Manifest | ConvertTo-Json -Depth 4 | Set-Content -Path $ManifestPath -Encoding UTF8

Write-Host "=== [4/4] Clean-Directory Extraction & Live Bridge Verification ===" -ForegroundColor Cyan
$VerifyDir = Join-Path $env:TEMP ("klyro_rc_verify_" + [Guid]::NewGuid().ToString("N"))
$ReportFile = Join-Path $env:TEMP ("klyro_rc_report_" + [Guid]::NewGuid().ToString("N") + ".json")
$ProfileDir = Join-Path $env:TEMP ("klyro_rc_profile_" + [Guid]::NewGuid().ToString("N"))

try {
    Expand-Archive -Path $ArchivePath -DestinationPath $VerifyDir -Force
    $ExtractedExe = Join-Path $VerifyDir "Klyro.UI.exe"
    if (-not (Test-Path $ExtractedExe)) { throw "Extracted package missing Klyro.UI.exe" }

    $proc = Start-Process -FilePath $ExtractedExe `
        -ArgumentList @("--self-test-bridge", "--self-test-report", $ReportFile, "--self-test-profile", $ProfileDir) `
        -PassThru -Wait
    if ($proc.ExitCode -ne 0) {
        throw "Clean-folder Klyro.UI.exe self-test failed with exit code $($proc.ExitCode)."
    }
    $reportRaw = Get-Content -Path $ReportFile -Raw
    Write-Host "Clean-folder RC self-test report: $reportRaw" -ForegroundColor Green
    $reportObj = $reportRaw | ConvertFrom-Json
    if (-not ($reportObj.passed -and $reportObj.nonceMatched -and $reportObj.offlineOriginVerified)) {
        throw "Clean-folder RC self-test report did not pass."
    }
} finally {
    if (Test-Path $VerifyDir) { Remove-Item -Recurse -Force $VerifyDir -ErrorAction SilentlyContinue }
    if (Test-Path $ReportFile) { Remove-Item -Force $ReportFile -ErrorAction SilentlyContinue }
    if (Test-Path $ProfileDir) { Remove-Item -Recurse -Force $ProfileDir -ErrorAction SilentlyContinue }
    if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir -ErrorAction SilentlyContinue }
}

Write-Host "Packaged private RC successfully:" -ForegroundColor Green
Write-Host "  Archive : $ArchivePath ($SizeBytes bytes)"
Write-Host "  SHA-256 : $Hash"
Write-Host "  Manifest: $ManifestPath"
