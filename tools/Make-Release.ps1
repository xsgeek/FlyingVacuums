<#
.SYNOPSIS
    Builds Release for ARM64 and x64, runs the tests, and makes one zip for each, ready to attach to a GitHub
    release: out\release\BeforeLightFlyingVacuums-<version>-<arch>.zip.

.DESCRIPTION
    Each zip holds FlyingVacuums.scr, FlyingVacuums.Host.exe (the tray app that serves MCP, self-contained),
    Install.ps1, Uninstall.ps1, README.md and LICENSE. Nothing is uploaded.
#>
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')

# The version, from src\core\version.h.
$header = Get-Content (Join-Path $root 'src\core\version.h') -Raw
$parts = 'major', 'minor', 'patch' | ForEach-Object { [regex]::Match($header, "version_$_ = (\d+)").Groups[1].Value }
$version = $parts -join '.'

# MSBuild that runs natively on this machine.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
$native = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'amd64' }
$msbuild = Join-Path $vs "MSBuild\Current\Bin\$native\MSBuild.exe"
if (-not (Test-Path $msbuild)) { $msbuild = Join-Path $vs 'MSBuild\Current\Bin\MSBuild.exe' }

$release = Join-Path $root 'out\release'
New-Item -ItemType Directory -Force $release | Out-Null
foreach ($arch in 'ARM64', 'x64') {
    & $msbuild (Join-Path $root 'FlyingVacuums.slnx') -restore -t:Build -p:Configuration=Release "-p:Platform=$arch" -m -nologo -v:minimal
    if ($LASTEXITCODE -ne 0) { throw "The $arch build failed." }
    $out = Join-Path $root "out\$arch\Release"
    & (Join-Path $out 'CoreTests.exe') | Select-Object -Last 1
    if ($LASTEXITCODE -ne 0) { throw "The $arch tests failed." }
    & dotnet publish (Join-Path $root 'src\Host\FlyingVacuums.Host.csproj') -c Release -r "win-$($arch.ToLower())" "-p:Platform=$arch" -nologo -v:q
    if ($LASTEXITCODE -ne 0) { throw "The $arch host did not publish." }

    $stage = Join-Path $release "stage-$arch"
    Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
    New-Item -ItemType Directory $stage | Out-Null
    Copy-Item (Join-Path $out 'FlyingVacuums.scr'), (Join-Path $out 'FlyingVacuums.Host.exe'), (Join-Path $root 'install\Install.ps1'), (Join-Path $root 'install\Uninstall.ps1'),
        (Join-Path $root 'README.md'), (Join-Path $root 'LICENSE') $stage
    $zip = Join-Path $release "BeforeLightFlyingVacuums-$version-$($arch.ToLower()).zip"
    Remove-Item $zip -ErrorAction SilentlyContinue
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $zip
    Remove-Item -Recurse -Force $stage
    Write-Host "made $zip"
}
