[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$ArchivePath,
    [Parameter(Mandatory = $true)]
    [string]$ManifestPath,
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA "Programs\Klyro")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $ArchivePath)) { throw "Archive not found: $ArchivePath" }
if (-not (Test-Path $ManifestPath)) { throw "Manifest not found: $ManifestPath" }

$manifest = Get-Content -Path $ManifestPath -Raw | ConvertFrom-Json
$actualHash = (Get-FileHash -Path $ArchivePath -Algorithm SHA256).Hash.ToLowerInvariant()
if ($actualHash -ne $manifest.sha256.ToLowerInvariant()) {
    throw "SHA-256 verification failed! Expected $($manifest.sha256), got $actualHash. Aborting install."
}

Write-Host "SHA-256 verified ($actualHash). Installing Klyro $($manifest.version) to $InstallDir..." -ForegroundColor Cyan
if (Test-Path $InstallDir) {
    Remove-Item -Recurse -Force $InstallDir
}
New-Item -ItemType Directory -Path $InstallDir -Force | Out-Null
Expand-Archive -Path $ArchivePath -DestinationPath $InstallDir -Force

# Create Start Menu shortcut (launch-on-login remains DISABLED by default).
$startMenuDir = Join-Path $env:APPDATA "Microsoft\Windows\Start Menu\Programs"
$shortcutPath = Join-Path $startMenuDir "Klyro.lnk"
$wsh = New-Object -ComObject WScript.Shell
$shortcut = $wsh.CreateShortcut($shortcutPath)
$shortcut.TargetPath = Join-Path $InstallDir "Klyro.UI.exe"
$shortcut.WorkingDirectory = $InstallDir
$shortcut.Description = "Klyro — Private Local-First Windows 11 AI Desktop Agent"
$shortcut.Save()

Write-Host "Klyro $($manifest.version) installed cleanly. Launch-on-login is disabled by default." -ForegroundColor Green
