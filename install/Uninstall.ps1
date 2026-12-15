<#
.SYNOPSIS
    Removes Before Light Flying Vacuums for you (the signed-in user). The same as removing it in Settings > Apps.

.PARAMETER Quiet
    No questions or messages. Your settings are kept.
#>
param([switch]$Quiet)
$ErrorActionPreference = 'Stop'

$program = Join-Path $env:LOCALAPPDATA 'Programs\FlyingVacuums\FlyingVacuums.scr'
if (-not (Test-Path $program)) {
    Write-Host 'Before Light Flying Vacuums is not installed.'
    return
}
$start = [Diagnostics.ProcessStartInfo]::new($program, $(if ($Quiet) { '/uninstall /quiet' } else { '/uninstall' }))
$start.UseShellExecute = $false
$process = [Diagnostics.Process]::Start($start)
$process.WaitForExit()
switch ($process.ExitCode) {
    0 { Write-Host 'Before Light Flying Vacuums has been removed.' }
    1 { Write-Host 'Nothing was removed.' }
    default { throw "The uninstall did not finish (exit code $($process.ExitCode))." }
}
