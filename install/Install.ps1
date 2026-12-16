<#
.SYNOPSIS
    Installs Before Light Flying Vacuums for you (the signed-in user). No admin rights are needed or used.

.DESCRIPTION
    Finds FlyingVacuums.scr next to this script (a release zip) or in the repository's build output, and runs
    "FlyingVacuums.scr /install". That copies it to %LOCALAPPDATA%\Programs\FlyingVacuums, adds a Start menu entry
    for its settings and an entry in Settings > Apps.

.PARAMETER SetDefault
    Also make it your screen saver.

.PARAMETER Quiet
    No questions or messages.

.PARAMETER Configuration
    In a repository checkout: which build to install, Release (default) or Debug.

.EXAMPLE
    powershell -ExecutionPolicy Bypass -File .\Install.ps1 -SetDefault
#>
param([switch]$SetDefault, [switch]$Quiet, [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release')
$ErrorActionPreference = 'Stop'

$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64' -or $env:PROCESSOR_ARCHITEW6432 -eq 'ARM64') { 'ARM64' } else { 'x64' }
$candidates = @(
    (Join-Path $PSScriptRoot 'FlyingVacuums.scr'),                                  # a release zip
    (Join-Path $PSScriptRoot "..\out\$arch\$Configuration\FlyingVacuums.scr")       # a repository build
)
$program = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $program) {
    throw "FlyingVacuums.scr was not found. Build the $arch $Configuration configuration first, or run this from a release zip."
}
$program = (Resolve-Path $program).Path

# In a repository build, the host (the tray app that serves MCP) is published next to the screen saver first.
$project = Join-Path $PSScriptRoot '..\src\Host\FlyingVacuums.Host.csproj'
if ((Test-Path $project) -and -not (Test-Path (Join-Path $PSScriptRoot 'FlyingVacuums.scr'))) {
    if (Get-Command dotnet -ErrorAction SilentlyContinue) {
        & dotnet publish $project -c $Configuration -r "win-$($arch.ToLower())" "-p:Platform=$arch" -nologo -v:q
        if ($LASTEXITCODE -ne 0) { throw 'The host did not build.' }
    } else {
        Write-Warning 'dotnet was not found, so the host (MCP) is not installed. The screen saver works without it.'
    }
}

$arguments = @('/install')
if ($SetDefault) { $arguments += '/set-default' }
if ($Quiet) { $arguments += '/quiet' }

# A .scr can't be started with Start-Process or the call operator without losing its arguments.
$start = [Diagnostics.ProcessStartInfo]::new($program, ($arguments -join ' '))
$start.UseShellExecute = $false
$process = [Diagnostics.Process]::Start($start)
$process.WaitForExit()
if ($process.ExitCode -ne 0) { throw "The install did not finish (exit code $($process.ExitCode))." }
Write-Host "Before Light Flying Vacuums is installed in $env:LOCALAPPDATA\Programs\FlyingVacuums."
