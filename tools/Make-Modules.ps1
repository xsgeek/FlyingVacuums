<#
.SYNOPSIS
    Makes a zip of every scene in scenes\, ready to share: finished-modules\<id>.zip.

.DESCRIPTION
    Each zip holds scene.json and the pictures it names, at the top, as docs/scene-format.md describes. The same scene
    always gives the same zip, so only real changes show up in git. Run it after changing a scene.

    -Folder adds a zip of a module from somewhere else, such as one you approved:
    %LOCALAPPDATA%\FlyingVacuums\modules\<id>.
#>
param([string[]]$Folder = @())
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$out = Join-Path $root 'finished-modules'
New-Item -ItemType Directory -Force $out | Out-Null
$utf8 = [Text.UTF8Encoding]::new($false)
$when = [DateTimeOffset]::new(2026, 1, 1, 0, 0, 0, [TimeSpan]::Zero)

$folders = @(Get-ChildItem -Directory (Join-Path $root 'scenes') | ForEach-Object FullName) + $Folder
foreach ($from in $folders) {
    $scene = Get-Content -Raw (Join-Path $from 'scene.json') | ConvertFrom-Json
    $path = Join-Path $out "$($scene.id).zip"
    $zip = [IO.Compression.ZipArchive]::new([IO.File]::Create($path), [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($file in @('scene.json') + @($scene.pictures.file | Select-Object -Unique)) {
            $text = [IO.File]::ReadAllText((Join-Path $from $file)).Replace("`r`n", "`n")
            $entry = $zip.CreateEntry($file)
            $entry.LastWriteTime = $when
            $stream = $entry.Open()
            $stream.Write($utf8.GetBytes($text))
            $stream.Dispose()
        }
    }
    finally { $zip.Dispose() }
    Write-Host "made $path"
}
