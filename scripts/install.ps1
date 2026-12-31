# FastCi installer for Windows x86_64 (MSVC + MASM64).
# Usage:
#   irm https://raw.githubusercontent.com/seregonwar/FastCi/main/scripts/install.ps1 | iex
# Copyright (c) 2026 Seregon.
# SPDX-License-Identifier: GPL-3.0-only
param(
    [string]$Version = "latest",
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA "FastCi\bin"),
    [switch]$NoPathUpdate
)

$ErrorActionPreference = "Stop"
$Repo = "seregonwar/FastCi"

if ($Version -eq "latest") {
    $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/latest" -Headers @{ "User-Agent" = "FastCi-Installer" }
    $Version = $rel.tag_name
}

$Asset = "fastci-$Version-windows-x86_64-native.zip"
$BaseUrl = "https://github.com/$Repo/releases/download/$Version"
$TmpDir = Join-Path ([System.IO.Path]::GetTempPath()) ("fastci-install-" + [System.Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

try {
    $ZipPath = Join-Path $TmpDir $Asset
    $SumPath = Join-Path $TmpDir "SHA256SUMS.txt"

    Write-Host "Downloading FastCi $Version (windows/x86_64/native)..."
    Invoke-WebRequest -Uri "$BaseUrl/$Asset" -OutFile $ZipPath
    Invoke-WebRequest -Uri "$BaseUrl/SHA256SUMS.txt" -OutFile $SumPath

    $Expected = $null
    foreach ($line in Get-Content $SumPath) {
        if ($line -match '^([0-9a-fA-F]{64})\s+\*?(.+)$' -and $Matches[2].Trim() -eq $Asset) {
            $Expected = $Matches[1].ToLowerInvariant()
            break
        }
    }
    if (-not $Expected) {
        throw "Asset $Asset not found in SHA256SUMS.txt"
    }

    $Actual = (Get-FileHash -Path $ZipPath -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($Expected -ne $Actual) {
        throw "SHA-256 mismatch for ${Asset}: expected=$Expected actual=$Actual"
    }
    Write-Host "Verified SHA-256: $Actual"

    New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
    Expand-Archive -Path $ZipPath -DestinationPath $InstallDir -Force

    if (-not $NoPathUpdate) {
        $userPath = [Environment]::GetEnvironmentVariable("Path", "User")
        if (-not $userPath) { $userPath = "" }
        $parts = $userPath -split ';' | Where-Object { $_ -ne "" }
        if ($parts -notcontains $InstallDir) {
            $newPath = ($parts + $InstallDir) -join ';'
            [Environment]::SetEnvironmentVariable("Path", $newPath, "User")
            Write-Host "Added $InstallDir to your User PATH (restart terminal to apply)."
        }
    }

    $BinPath = Join-Path $InstallDir "fastci.exe"
    Write-Host "Installed FastCi -> $BinPath"
    & $BinPath version
    if ($LASTEXITCODE -ne 0) {
        throw "fastci version failed with exit code $LASTEXITCODE"
    }
} finally {
    if (Test-Path $TmpDir) {
        Remove-Item -Recurse -Force $TmpDir
    }
}
