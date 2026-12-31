<#
.SYNOPSIS
    Measures what Before Light Flying Vacuums costs: processor, memory and GPU, for each module and mode, next to a
    quiet machine and Windows' own Mystify.

.DESCRIPTION
    Runs each case for -Seconds, one after another, and samples the saver's process once a second:
      - processor: share of one core (100 = one core busy)
      - working set and private bytes, in MB
      - GPU: 3D engine use (percent of the GPU) and dedicated and shared GPU memory, from the "GPU Engine" and
        "GPU Process Memory" performance counters
    It also reads the saver's own timing log (frames a second, processor time a frame, instances a frame).
    The first 15 seconds of each case (start-up and the one-off art bake) are left out of the summary.

    Cases: idle (nothing running), each module at full, Cycle, low, black, and Mystify (with -Fullscreen).

    -Fullscreen runs the real saver (/s) on every monitor, as Windows would, so the screen is taken over for the whole
    run: start it and leave the machine alone, as a mouse move or key press ends a case early (it is marked). Without
    it, each case is a 1280 x 720 window (/w), which is easier to watch but not the real thing.

    Writes samples.csv and summary.md into -Out (default: a new folder in %TEMP%) and prints the summary. Nothing in
    the results names the machine; add a hardware line by hand when you publish them.

.EXAMPLE
    pwsh -File tools\measure.ps1 -Seconds 60
.EXAMPLE
    pwsh -File tools\measure.ps1 -Fullscreen -Seconds 120 -Cases idle,vacuums,low,black,mystify
#>
param(
    [string]$Saver,
    [int]$Seconds = 60,
    [string[]]$Cases = @('idle', 'vacuums', 'starfield', 'starfield-warp', 'star-field-ii', 'quiet-snow', 'aquarium', 'cycle', 'low', 'black', 'mystify'),
    [switch]$Fullscreen,
    [string]$Out
)
$ErrorActionPreference = 'Stop'
$Cases = @($Cases | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ }) # "pwsh -File" passes a, b as one word
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$warmup = 15

if (-not $Saver) {
    $arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'ARM64' } else { 'x64' }
    $Saver = @((Join-Path $root "out\$arch\Release\FlyingVacuums.scr"),
               (Join-Path $env:LOCALAPPDATA 'Programs\FlyingVacuums\FlyingVacuums.scr')) | Where-Object { Test-Path $_ } | Select-Object -First 1
    if (-not $Saver) { throw 'No FlyingVacuums.scr found: build it, install it, or give -Saver.' }
}
if (-not $Out) { $Out = Join-Path $env:TEMP ("fv-measure-" + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force $Out | Out-Null
if (Get-Process FlyingVacuums -ErrorAction SilentlyContinue) { throw 'The screen saver is running: close it first.' }

$cores = [Environment]::ProcessorCount
$where = if ($Fullscreen) { '/s' } else { '/w' }

# Each case: what to run. A module case uses /module; low and black play the vacuums in that mode.
function Get-Arguments([string]$case, [string]$log) {
    $common = @('/exit-after', ($Seconds + 2), '/log', $log)
    switch ($case) {
        'low'   { return @($where, '/module', 'vacuums', '/mode', 'low') + $common }
        'black' { return @($where, '/module', 'vacuums', '/mode', 'black') + $common }
        'cycle' { return @($where, '/module', 'cycle', '/set', 'minutes=1', '/mode', 'full') + $common }
        default { return @($where, '/module', $case, '/mode', 'full') + $common }
    }
}

function Start-Program([string]$path, [string[]]$arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new($path)
    $start.UseShellExecute = $false # the shell would run a .scr as "/S" and drop the arguments
    foreach ($a in $arguments) { $start.ArgumentList.Add([string]$a) }
    return [Diagnostics.Process]::Start($start)
}

# GPU use and memory of one process, from the performance counters (summed over its engines and adapters).
function Get-Gpu([int]$id) {
    $paths = @("\GPU Engine(pid_${id}_*engtype_3D)\Utilization Percentage",
               "\GPU Process Memory(pid_${id}_*)\Dedicated Usage",
               "\GPU Process Memory(pid_${id}_*)\Shared Usage")
    $result = @{ Gpu3D = 0.0; DedicatedMB = 0.0; SharedMB = 0.0 }
    try {
        $samples = (Get-Counter -Counter $paths -ErrorAction SilentlyContinue).CounterSamples
    } catch { return $result }
    foreach ($s in $samples) {
        if ($s.Path -like '*utilization percentage') { $result.Gpu3D += $s.CookedValue }
        elseif ($s.Path -like '*dedicated usage') { $result.DedicatedMB += $s.CookedValue / 1MB }
        elseif ($s.Path -like '*shared usage') { $result.SharedMB += $s.CookedValue / 1MB }
    }
    return $result
}

# The whole GPU's 3D use: for idle, and as a check.
function Get-TotalGpu {
    try {
        $samples = (Get-Counter -Counter '\GPU Engine(*engtype_3D)\Utilization Percentage' -ErrorAction SilentlyContinue).CounterSamples
        return ($samples | Measure-Object -Property CookedValue -Sum).Sum
    } catch { return 0 }
}

$rows = [Collections.Generic.List[object]]::new()
$summary = [Collections.Generic.List[object]]::new()
Write-Host "Saver: $Saver"
Write-Host "Cases: $($Cases -join ', '), $Seconds s each, $(if ($Fullscreen) { 'full screen' } else { 'in a 1280 x 720 window' })"

foreach ($case in $Cases) {
    Write-Host "-- $case"
    $log = Join-Path $Out "$case.log"
    $process = $null
    $ended = $false
    if ($case -eq 'mystify') {
        if (-not $Fullscreen) { Write-Host '   skipped: Mystify only runs full screen (-Fullscreen)'; continue }
        $process = Start-Program (Join-Path $env:WINDIR 'System32\Mystify.scr') @('/s')
    } elseif ($case -ne 'idle') {
        $process = Start-Program $Saver (Get-Arguments $case $log)
    }
    $previous = $null
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
        Start-Sleep -Milliseconds 1000
        $t = [Math]::Round($clock.Elapsed.TotalSeconds, 1)
        $row = [ordered]@{ case = $case; seconds = $t; cpu_percent_of_core = 0.0; working_set_mb = 0.0; private_mb = 0.0;
                           gpu_3d_percent = 0.0; gpu_dedicated_mb = 0.0; gpu_shared_mb = 0.0; gpu_total_3d_percent = 0.0 }
        if ($process) {
            if ($process.HasExited) { $ended = $true; break }
            $process.Refresh()
            $cpu = $process.TotalProcessorTime.TotalSeconds
            if ($previous) { $row.cpu_percent_of_core = [Math]::Round(100 * ($cpu - $previous.cpu) / ($t - $previous.t), 2) }
            $previous = @{ cpu = $cpu; t = $t }
            $row.working_set_mb = [Math]::Round($process.WorkingSet64 / 1MB, 1)
            $row.private_mb = [Math]::Round($process.PrivateMemorySize64 / 1MB, 1)
            $gpu = Get-Gpu $process.Id
            $row.gpu_3d_percent = [Math]::Round($gpu.Gpu3D, 2)
            $row.gpu_dedicated_mb = [Math]::Round($gpu.DedicatedMB, 1)
            $row.gpu_shared_mb = [Math]::Round($gpu.SharedMB, 1)
        }
        $row.gpu_total_3d_percent = [Math]::Round((Get-TotalGpu), 2)
        $rows.Add([pscustomobject]$row)
    }
    if ($process -and -not $process.HasExited) {
        if ($case -eq 'mystify') { $process.Kill() } else { $process.WaitForExit(10000) | Out-Null; if (-not $process.HasExited) { $process.Kill() } }
    }
    if ($process -and $clock.Elapsed.TotalSeconds -lt $Seconds - 2) { $ended = $true }

    # The summary leaves out start-up.
    $steady = @($rows | Where-Object { $_.case -eq $case -and $_.seconds -ge $warmup })
    $avg = { param($name) if ($steady.Count) { [Math]::Round(($steady | Measure-Object -Property $name -Average).Average, 2) } else { 0 } }
    $max = { param($name) if ($steady.Count) { [Math]::Round(($steady | Measure-Object -Property $name -Maximum).Maximum, 1) } else { 0 } }
    # The saver's own timing lines, every 10 seconds: "full: 30.0 fps, frame work 0.071 ms, processor 0.512 ms a frame, 120 instances a frame, ..."
    $fps = ''; $frameMs = ''; $instances = ''
    if (Test-Path $log) {
        $timing = @(Select-String -Path $log -Pattern '(\w+): ([\d.]+) fps, frame work ([\d.]+) ms, processor ([\d.]+) ms a frame, (\d+) instances' |
                    ForEach-Object { $g = $_.Matches[0].Groups
                                     [pscustomobject]@{ Fps = [double]$g[2].Value; Ms = [double]$g[4].Value; Instances = [double]$g[5].Value } })
        if ($timing.Count) {
            $fps = [Math]::Round(($timing | Measure-Object -Property Fps -Average).Average, 1)
            $frameMs = [Math]::Round(($timing | Measure-Object -Property Ms -Average).Average, 3)
            $instances = [Math]::Round(($timing | Measure-Object -Property Instances -Average).Average)
        }
    }
    $summary.Add([pscustomobject][ordered]@{
        Case = $case + $(if ($ended) { ' (ended early)' } else { '' })
        'Processor, % of a core' = & $avg 'cpu_percent_of_core'
        'Working set MB' = & $avg 'working_set_mb'
        'Private MB' = & $avg 'private_mb'
        'GPU 3D %' = & $avg 'gpu_3d_percent'
        'GPU dedicated MB' = & $max 'gpu_dedicated_mb'
        'GPU shared MB' = & $max 'gpu_shared_mb'
        'Whole GPU 3D %' = & $avg 'gpu_total_3d_percent'
        'fps' = $fps
        'Processor ms a frame' = $frameMs
        'Instances' = $instances
    })
}

$rows | Export-Csv -NoTypeInformation (Join-Path $Out 'samples.csv')
$columns = $summary[0].PSObject.Properties.Name
$lines = @("| $($columns -join ' | ') |", "|$((@('---') * $columns.Count) -join '|')|")
foreach ($s in $summary) { $lines += "| $(($columns | ForEach-Object { $s.$_ }) -join ' | ') |" }
$header = @(
    "Measured $(Get-Date -Format 'yyyy-MM-dd'), $Seconds s a case ($warmup s of start-up left out), " +
    "$(if ($Fullscreen) { 'full screen on every monitor' } else { 'a 1280 x 720 window' }), $env:PROCESSOR_ARCHITECTURE build, $cores logical processors.",
    '')
($header + $lines) | Set-Content (Join-Path $Out 'summary.md') -Encoding utf8NoBOM
Write-Host ''
$header + $lines | ForEach-Object { Write-Host $_ }
Write-Host ''
Write-Host "Samples and logs: $Out"
