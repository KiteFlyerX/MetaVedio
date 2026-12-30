<#
.SYNOPSIS
  Review a native --portrait-study take in one self-contained HTML file.
.EXAMPLE
  .\scripts\export-portrait.ps1 -Current out\test-A -OutputFile out\Portrait.html
.PARAMETER Before
  Optional earlier study with the same actors and calibration. Neutral bone fingerprints may differ.
.PARAMETER Motion
  Optional --portrait-motion directory from the same cast and build as Current.
.PARAMETER BeforeMotion
  Optional --portrait-motion directory matching Before and the same shot.
.PARAMETER IncludeReferences
  Include cropped source photos produced with --portrait-study-refs.
  Treat the output page as private when this is enabled.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile,
    [string]$Before,
    [switch]$IncludeReferences,
    [string]$Motion,
    [string]$BeforeMotion
)
$ErrorActionPreference = 'Stop'
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if ([IO.Path]::GetExtension($output) -ne '.html') { throw 'Expected an HTML output path' }
if (Test-Path -LiteralPath $output) { throw "Output already exists at $output" }

function Read-PortraitBytes([string]$Name,[int]$MaxBytes) {
    $file = Get-Item -LiteralPath (Join-Path $root.FullName $Name)
    if ($file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $file.Length -lt 64 -or $file.Length -gt $MaxBytes) { throw "Invalid portrait file $Name" }
    return ,([IO.File]::ReadAllBytes($file.FullName))
}

function Convert-PortraitImage([byte[]]$b,[string]$Name) {
    if ($b[0] -ne 255 -or $b[1] -ne 216 -or $b[-2] -ne 255 -or $b[-1] -ne 217) {
        throw "Incomplete portrait JPEG $Name"
    }
    # Require a baseline frame of the expected dimensions and a scan.
    $i = 2
    $frame = $false
    while ($i+10 -lt $b.Length -and $b[$i] -eq 255) {
        $marker = $b[$i+1]
        $length = 256*$b[$i+2]+$b[$i+3]
        if ($length -lt 2 -or $i+2+$length -ge $b.Length-2) { break }
        if ($marker -eq 192) {
            $height = 256*$b[$i+5]+$b[$i+6]
            $width = 256*$b[$i+7]+$b[$i+8]
            if ($frame -or $length -lt 8 -or $b[$i+4] -ne 8 -or $width -ne 608 -or $height -ne 608) { break }
            $frame = $true
        }
        if ($marker -eq 218) {
            if (!$frame -or $length -lt 6) { break }
            return [Convert]::ToBase64String($b)
        }
        $i += 2+$length
    }
    throw "Expected a 608 by 608 native JPEG in $Name"
}

function Read-PortraitImage([string]$Name) {
    return Convert-PortraitImage (Read-PortraitBytes $Name 4MB) $Name
}

function Read-PortraitMotion([string]$Directory,[hashtable]$Actors,[hashtable]$Cues) {
    $frames = @{}
    if (!$Directory) { return $frames }
    $files = @(Get-ChildItem -LiteralPath $Directory -File -Filter 'Motion-*.avi')
    if ($files.Count -ne $Actors.Count) { throw 'Unexpected motion take count' }
    foreach ($file in $files) {
        if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $file.Length -gt 48MB -or
            $file.Name -cnotmatch '^Motion-([01])-([0-9A-F]{16})-([0-9A-F]{8})\.avi$') {
            throw 'Invalid portrait motion file'
        }
        $actor = $Matches[1]
        $cue = $Matches[3]
        if ($frames.ContainsKey("$actor-0") -or $Actors[$actor] -ne $Matches[2] -or
            ($Cues.ContainsKey($actor) -and $Cues[$actor] -ne $cue)) {
            throw "Incompatible motion for actor $actor"
        }
        $Cues[$actor] = $cue
        $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($file.FullName))
        try {
            $header = foreach ($i in 0..55) { $reader.ReadUInt32() }
            if ($header[0] -ne 0x46464952 -or $header[1]+8 -ne $file.Length -or $header[2] -ne 0x20495641 -or
                $header[12] -ne 72 -or $header[16] -ne 608 -or $header[17] -ne 608 -or
                $header[28] -ne 0x47504a4d -or $header[32] -ne 1 -or $header[33] -ne 24 -or
                $header[35] -ne 72 -or $header[55] -ne 0x69766f6d) { throw 'Unexpected portrait film format' }
            $sizes = [int[]]::new(72)
            foreach ($i in 0..71) {
                if ($reader.ReadUInt32() -ne 0x63643030) { throw "Missing frame $i" }
                $size = $reader.ReadInt32()
                if ($size -lt 64 -or $size -gt 2MB) { throw "Invalid frame size at $i" }
                $sizes[$i] = $size
                $frames["$actor-$i"] = Convert-PortraitImage ($reader.ReadBytes($size)) "actor $actor frame $i"
                if ($size -band 1) { [void]$reader.ReadByte() }
            }
            if ($reader.ReadUInt32() -ne 0x31786469 -or $reader.ReadUInt32() -ne 1152) { throw 'Missing film index' }
            $offset = 4
            foreach ($size in $sizes) {
                if ($reader.ReadUInt32() -ne 0x63643030 -or $reader.ReadUInt32() -ne 16 -or
                    $reader.ReadUInt32() -ne $offset -or $reader.ReadUInt32() -ne $size) { throw 'Unexpected frame index' }
                $offset += 8 + $size + ($size -band 1)
            }
            if ($reader.BaseStream.Position -ne $file.Length) { throw 'Trailing film data' }
        } finally { $reader.Dispose() }
    }
    return $frames
}

$angles = @(-68,-36,0,36,68)
function Read-PortraitStudy([string]$Directory,[bool]$WithPhotos) {
    $root = Get-Item -LiteralPath $Directory
    if (!$root.PSIsContainer) { throw 'Expected a portrait study directory' }
    $manifest = [Text.Encoding]::ASCII.GetString((Read-PortraitBytes 'Portrait.csv' 8KB))
    $rows = ($manifest -replace '\r?\n\z','') -split '\r?\n'
    if ($rows.Count -notin 26,51 -or $rows[0] -cne 'actor,pose,yaw,look,skull') {
        throw 'Unexpected portrait study manifest'
    }
    $cast = @{}
    $seen = @{}
    foreach ($line in $rows[1..($rows.Count-1)]) {
        if ($line -cnotmatch '^([01]),([0-4]),(-68|-36|0|36|68),([0-9A-Fa-f]{8}),([0-9A-Fa-f]{8})$') {
            throw 'Invalid portrait study sample'
        }
        $actor = $Matches[1]
        $id = $actor+'-'+$Matches[2]+'-'+$Matches[3]
        $appearance = $Matches[4]+$Matches[5]
        if ($seen.ContainsKey($id)) { throw "Duplicate sample $id" }
        if ($cast.ContainsKey($actor) -and $cast[$actor] -ne $appearance) {
            throw "Appearance changed within actor $actor"
        }
        $seen[$id] = $true
        $cast[$actor] = $appearance
    }
    # Require every pose at every angle, including a take with only actor B.
    # No CSV text, filenames, digests or paths are interpolated into the page.
    $images = @{}
    $references = @{}
    foreach ($actor in ($cast.Keys | Sort-Object)) {
        if ($WithPhotos) {
            $look = $cast[$actor].Substring(0,8)
            foreach ($view in 0..2) {
                $name = "Reference-$actor-$look-$view.jpg"
                if ($view -ne 0 -and !(Test-Path -LiteralPath (Join-Path $root.FullName $name))) { continue }
                $references["$actor-$view"] = Read-PortraitImage $name
            }
        }
        foreach ($pose in 0..4) {
            foreach ($angle in $angles) {
                $id = "$actor-$pose-$angle"
                if (!$seen.ContainsKey($id)) { throw "Missing portrait sample $id" }
                $images[$id] = Read-PortraitImage "Portrait-$id.jpg"
            }
        }
    }
    return @{ cast=$cast; images=$images; references=$references }
}
$take = Read-PortraitStudy $Current $IncludeReferences.IsPresent
$cast = $take.cast
$images = $take.images
$references = $take.references
$previous = @{}
$previousMotion = @{}
$cues = @{}
if ($BeforeMotion -and (!$Motion -or !$Before)) { throw 'BeforeMotion requires both Motion and Before' }
$currentMotion = Read-PortraitMotion $Motion $cast $cues
if ($Before) {
    $prior = Read-PortraitStudy $Before $false
    if ($cast.Count -ne $prior.cast.Count) { throw 'Different actor counts' }
    foreach ($actor in $cast.Keys) {
        if (!$prior.cast.ContainsKey($actor) -or
            $prior.cast[$actor].Substring(0,8) -ne $cast[$actor].Substring(0,8)) {
            throw "Different reference or calibration for actor $actor"
        }
    }
    $previous = $prior.images
    $previousMotion = Read-PortraitMotion $BeforeMotion $prior.cast $cues
}
$dir = [IO.Path]::GetDirectoryName($output)
$review = @{
    actors = @($cast.Keys | Sort-Object | ForEach-Object { [int]$_ })
    angles = $angles
    images = $images
    references = $references
    previous = $previous
    motion = $currentMotion
    previousMotion = $previousMotion
    relight = (Test-Path -LiteralPath (Join-Path $dir 'Relight.html') -PathType Leaf)
    continuity = (Test-Path -LiteralPath (Join-Path $dir 'Continuity.html') -PathType Leaf)
    hair = (Test-Path -LiteralPath (Join-Path $dir 'Lin-hair.html') -PathType Leaf)
} | ConvertTo-Json -Depth 4 -Compress
$template = [IO.File]::ReadAllText((Join-Path $PSScriptRoot '..\docs\portrait.html'))
if (!$template.Contains('@@PORTRAIT@@')) { throw 'Invalid portrait template' }
$file = [IO.File]::Open($output,'CreateNew','Write','None')
try {
    $writer = [IO.StreamWriter]::new($file,[Text.UTF8Encoding]::new($false))
    try { $writer.Write($template.Replace('@@PORTRAIT@@',$review)) } finally { $writer.Dispose() }
} finally { $file.Dispose() }
"Saved $output ($($images.Count) portrait samples, $($references.Count) source previews, $($currentMotion.Count) motion frames, $($previousMotion.Count) prior frames)"
