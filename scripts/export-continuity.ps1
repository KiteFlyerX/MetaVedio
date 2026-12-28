<#
.SYNOPSIS
  Package the native --stumble or --stumble-preview identity and clothing views offline.
.EXAMPLE
  .\scripts\export-continuity.ps1 -Current out\test-B -Before out\test-A -OutputFile out\Continuity.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile,
    [string]$Before,
    [string]$BeforeFace
)
$ErrorActionPreference = 'Stop'
$root = (Get-Item -LiteralPath $Current).FullName
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if ([IO.Path]::GetExtension($output) -ne '.html') { throw 'Expected an HTML output path' }
foreach ($other in @($Before,$BeforeFace)) {
    if (!$other) { continue }
    foreach ($name in 'Stumble.ehp','Stumble.csv') {
        $reference = Get-FileHash -LiteralPath (Join-Path $other $name)
        $currentHash = Get-FileHash -LiteralPath (Join-Path $root $name)
        if ($reference.Hash -ne $currentHash.Hash) { throw "Different performance in $other ($name)" }
    }
}
function Read-NativeStill([string]$Folder,[string]$Name) {
    $file = Get-Item -LiteralPath (Join-Path $Folder $Name)
    if ($file.Length -lt 64 -or $file.Length -gt 4MB) { throw "Invalid image size in $Name" }
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    if ($bytes[0] -ne 255 -or $bytes[1] -ne 216 -or $bytes[-2] -ne 255 -or $bytes[-1] -ne 217) {
        throw "Incomplete JPEG in $Name"
    }
    return [Convert]::ToBase64String($bytes)
}
$rows = @(Import-Csv -LiteralPath (Join-Path $root 'Stumble.csv'))
$keyDelays = @(12,25,41)
$count = @(Get-ChildItem -LiteralPath $root -Filter 'Face-*.jpg' -File).Count
if ($count -ne 9 -and $count -ne 144) { throw 'Incomplete close-up sequence' }
$delays = if ($count -eq 144) { 1..48 } else { $keyDelays }
$views = foreach ($delay in $delays) {
    $frame = $rows.Count-49+$delay
    $row = $rows[$frame]
    if (!$row -or [int]$row.frame -ne $frame) { throw "Bad sample $frame" }
    $pictures = @()
    $reference = @()
    foreach ($angle in 0,41,68) {
        $name = 'Face-{0:000}-{1:00}.jpg' -f $frame,$angle
        $pictures += Read-NativeStill $root $name
        if ($BeforeFace -and $keyDelays -contains $delay) {
            $reference += Read-NativeStill $BeforeFace $name
        }
    }
    @{ frame=$frame; jaw=[int]$row.jaw_milli; lids=[int]$row.lids_milli; breath=[int]$row.breath_milli;
       images=$pictures; prior=$reference }
}
$poses = foreach ($frame in 250,40,44,85,135) {
    $name = 'Pose-{0:000}.jpg' -f $frame
    $prior = if ($Before) { Read-NativeStill $Before $name } else { $null }
    @{ frame=$frame; image=(Read-NativeStill $root $name); prior=$prior }
}
$movie = Test-Path -LiteralPath (Join-Path ([IO.Path]::GetDirectoryName($output)) 'Stumble.html') -PathType Leaf
$data = @{ shots=$views; poses=$poses; movie=$movie } | ConvertTo-Json -Depth 6 -Compress
$template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\docs\continuity.html'))
if (!$template.Contains('@@TAKE@@')) { throw 'Invalid comparison page' }
$enc = [Text.UTF8Encoding]::new($false)
$content = $enc.GetBytes($template.Replace('@@TAKE@@',$data))
$file = [IO.File]::Open($output,'CreateNew','Write','None')
try { $file.Write($content,0,$content.Length) } finally { $file.Dispose() }
"Saved $output ($($content.Length) bytes)"
