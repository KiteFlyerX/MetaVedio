<#
.SYNOPSIS
  Package native Lamp.csv and Lamp-*.jpg captures into an offline lighting review.
.PARAMETER CompareGeometry
  Allow depth differences between releases. Each capture still needs fixed geometry
  across the lighting sweep and the same actor and pose in corresponding samples.
.EXAMPLE
  .\scripts\export-relight.ps1 -Current out\test-B -Before out\test-A -OutputFile out\Relight.html
.EXAMPLE
  .\scripts\export-relight.ps1 -Current out\test-B -Before out\test-A -CompareGeometry -OutputFile out\Shape.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile,
    [string]$Before,
    [switch]$CompareGeometry
)
$ErrorActionPreference = 'Stop'
if ($CompareGeometry -and [string]::IsNullOrWhiteSpace($Before)) { throw '-CompareGeometry requires -Before' }
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if ([IO.Path]::GetExtension($output) -ne '.html') { throw 'Expected an HTML output path' }
if (Test-Path -LiteralPath $output) { throw "Output already exists at $output" }

function Read-LampSeries([string]$Folder) {
    $path = Join-Path $Folder 'Lamp.csv'
    $rows = [IO.File]::ReadAllLines($path)
    if (($rows.Count -notin 42,83) -or ($rows[0] -cne 'actor,view,step,angle,night,gaze,lid,depth,look')) {
        throw "Unexpected lighting manifest in $Folder"
    }
    $series = @{}
    foreach ($line in $rows[1..($rows.Count-1)]) {
        # Only numeric fields and hex digests can be embedded in the page.
        if ($line -cnotmatch '^([01]),([012]),([0-9]+),([0-9]+),([01]),([+-]?[0-9]+),([0-9]+),([a-fA-F0-9]{8}),([a-fA-F0-9]{8})$') {
            throw "Invalid lighting record in $path"
        }
        $actor, $view, $step, $angle, $night, $gaze, $lid = 1..7 | ForEach-Object { [int]$Matches[$_] }
        $name = 'Lamp-{0}-{1}-{2:00}.jpg' -f $actor,$view,$step
        if ($view -eq 2) {
            $valid = $step -le 8 -and $night -eq 0 -and $angle -eq 0 -and $lid -le 100
        } else {
            $expected = if ($step -lt 12) { 30*$step } else { 90*($step-12) }
            $valid = $step -le 15 -and $night -eq [int]($step -ge 12) -and $angle -eq $expected -and $lid -eq 100 -and $gaze -eq 0
        }
        if (!$valid -or $series.ContainsKey($name)) { throw "Invalid or duplicate sample $name in $path" }
        $series[$name] = [ordered]@{
            actor=$actor; view=$view; step=$step; angle=$angle; night=$night; gaze=$gaze; lid=$lid
            depth=$Matches[8]; look=$Matches[9]
        }
    }
    # 16 day/night samples from each portrait camera plus nine eye samples.
    foreach ($group in ($series.Values | Group-Object { $_['actor'] })) {
        if ($group.Count -ne 41) { throw "Incomplete actor sequence in $path" }
        $first = $group.Group[0]
        foreach ($row in $group.Group) {
            if ($row.look -ne $first.look) { throw "Actor changed within $path" }
            if ($row.view -eq 2) { continue }
            $start = 'Lamp-{0}-{1}-00.jpg' -f $row.actor,$row.view
            if ($row.depth -ne $series[$start].depth) { throw "Geometry changed during relighting in $path" }
        }
    }
    return $series
}

function Read-LampImage([string]$Folder,[string]$Name) {
    $file = Get-Item -LiteralPath (Join-Path $Folder $Name)
    if ($file.Length -lt 64 -or $file.Length -gt 4MB) { throw "Invalid image size in $Name" }
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    if ($bytes[0] -ne 255 -or $bytes[1] -ne 216 -or $bytes[-2] -ne 255 -or $bytes[-1] -ne 217) {
        throw "Incomplete JPEG in $Name"
    }
    # The native encoder writes a baseline JPEG. Skip variable-length header
    # segments and verify the frame dimensions without loading a bitmap library.
    $i = 2
    while ($i+10 -lt $bytes.Length -and $bytes[$i] -eq 255) {
        $size = 256*$bytes[$i+2]+$bytes[$i+3]
        if ($size -lt 2 -or $i+2+$size -gt $bytes.Length) { break }
        if ($bytes[$i+1] -eq 192) {
            $height = 256*$bytes[$i+5]+$bytes[$i+6]
            $width = 256*$bytes[$i+7]+$bytes[$i+8]
            if ($size -lt 8 -or $width -ne 608 -or $height -ne 608) { break }
            return [Convert]::ToBase64String($bytes)
        }
        if ($bytes[$i+1] -eq 218) { break }
        $i += 2+$size
    }
    throw "Expected a 608 by 608 native still in $Name"
}

$root = (Get-Item -LiteralPath $Current).FullName
$currentFrames = Read-LampSeries $root
$depthChanges = 0
if ($Before) {
    $prior = (Get-Item -LiteralPath $Before).FullName
    $priorFrames = Read-LampSeries $prior
    if ($priorFrames.Count -ne $currentFrames.Count) { throw 'Different actor counts' }
    foreach ($name in $currentFrames.Keys) {
        if (!$priorFrames.ContainsKey($name)) { throw "Missing comparison frame $name" }
        foreach ($field in $currentFrames[$name].Keys) {
            if ($currentFrames[$name][$field] -ne $priorFrames[$name][$field]) {
                if ($CompareGeometry -and $field -eq 'depth') {
                    $depthChanges++
                    continue
                }
                throw "Mismatched $field for $name"
            }
        }
    }
}
$frames = foreach ($name in ($currentFrames.Keys | Sort-Object)) {
    $frame = $currentFrames[$name]
    $frame.image = Read-LampImage $root $name
    if ($Before) { $frame.prior = Read-LampImage $prior $name }
    if ($CompareGeometry) { $frame.priorDepth = $priorFrames[$name].depth.ToUpperInvariant() }
    $frame.depth = $frame.depth.ToUpperInvariant()
    $frame
}
$link = Join-Path ([IO.Path]::GetDirectoryName($output)) 'Continuity.html'
$review = @{
    frames=$frames; paired=[bool]$Before; compareGeometry=[bool]$CompareGeometry; depthChanges=$depthChanges
    continuity=([IO.Path]::GetFileName($output) -ne 'Continuity.html' -and (Test-Path -LiteralPath $link -PathType Leaf))
} | ConvertTo-Json -Depth 4 -Compress
$template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\docs\relight.html'))
if (!$template.Contains('@@LAMP@@')) { throw 'Invalid lighting review template' }
$file = [IO.File]::Open($output,'CreateNew','Write','None')
try {
    $writer = [IO.StreamWriter]::new($file,[Text.UTF8Encoding]::new($false))
    try { $writer.Write($template.Replace('@@LAMP@@',$review)) } finally { $writer.Dispose() }
} finally { $file.Dispose() }
"Saved $output ($($frames.Count) lighting samples)"
