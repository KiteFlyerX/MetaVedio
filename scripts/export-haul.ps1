<#
.SYNOPSIS
    Export the two haul cameras, the overload take and their force traces for offline review.
.EXAMPLE
    .\scripts\export-haul.ps1 -Current out\test-B -OutputFile out\Haul.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Never embed an unchecked CSV cell in the page. The row index must be the
# original frame index so missing rows cannot silently shift the graphs.
function Read-HaulData([string]$File) {
    $csv = Get-Item -LiteralPath $File
    if ($csv.Length -gt 1MB) { throw "Unexpected telemetry size: $File" }
    $lines = [IO.File]::ReadAllLines($csv.FullName)
    if ($lines.Length -lt 2 -or $lines.Length -gt 1441 -or
        $lines[0] -cne 'frame,mass,force,height,travel,grip') {
        throw "Expected 1 to 1440 rows with the studio telemetry header: $File"
    }
    $mass = 0
    for ($i = 1; $i -lt $lines.Length; $i++) {
        if ($lines[$i] -notmatch '^-?[0-9]+(,-?[0-9]+){5}$') {
            throw "Expected six integers in row $i of $File"
        }
        $row = [int[]]($lines[$i] -split ',')
        if ($i -eq 1) { $mass = $row[1] }
        if ($row[0] -ne $i-1 -or $mass -le 0 -or $row[1] -ne $mass -or
            $row[2] -lt 0 -or $row[5] -lt 0 -or $row[5] -gt 100) {
            throw "Invalid telemetry in row $i of $File"
        }
        '[' + ($row -join ',') + ']'
    }
}

# Stream the studio's single-track MJPEG file in native/media.c order.
# Check timestamps and the complete index before publishing the page.
function Write-HaulVideo([IO.StreamWriter]$Writer, [string]$File, [int]$Frames) {
    $movie = Get-Item -LiteralPath $File
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($movie.FullName))
    try {
        $h = foreach ($word in 0..55) { $reader.ReadUInt32() }
        if ($h[0] -ne 0x46464952 -or $h[1]+8 -ne $movie.Length -or $h[2] -ne 0x20495641 -or
            $h[12] -ne $Frames -or $h[14] -ne 1 -or $h[16] -ne 960 -or $h[17] -ne 540 -or
            $h[27] -ne 0x73646976 -or $h[28] -ne 0x47504a4d -or $h[32] -ne 1 -or
            $h[33] -ne 24 -or $h[35] -ne $Frames -or $h[44] -ne 960 -or $h[45] -ne 540 -or
            $h[47] -ne 0x47504a4d -or $h[55] -ne 0x69766f6d) {
            throw "Expected $Frames frames of 960 x 540 MJPEG at 24 fps: $File"
        }
        $sizes = [int[]]::new($Frames)
        for ($i = 0; $i -lt $Frames; $i++) {
            if ($reader.ReadUInt32() -ne 0x63643030) { throw "Missing frame $i in $File" }
            $size = $reader.ReadInt32()
            if ($size -lt 4 -or $size -gt 16MB) { throw "Invalid frame size at $i in $File" }
            $jpeg = $reader.ReadBytes($size)
            if ($jpeg.Length -ne $size -or $jpeg[0] -ne 255 -or $jpeg[1] -ne 216 -or
                $jpeg[-2] -ne 255 -or $jpeg[-1] -ne 217) { throw "Invalid JPEG at $i in $File" }
            if ($size -band 1) { [void]$reader.ReadByte() }
            $sizes[$i] = $size
            $Writer.Write('<script type="application/octet-stream">')
            $Writer.Write([Convert]::ToBase64String($jpeg))
            $Writer.WriteLine('</script>')
        }
        if ($reader.BaseStream.Position -ne 220+$h[54] -or $reader.ReadUInt32() -ne 0x31786469 -or
            $reader.ReadUInt32() -ne $Frames*16) { throw "Invalid movie index: $File" }
        $offset = 4
        foreach ($size in $sizes) {
            if ($reader.ReadUInt32() -ne 0x63643030 -or $reader.ReadUInt32() -ne 16 -or
                $reader.ReadUInt32() -ne $offset -or $reader.ReadUInt32() -ne $size) {
                throw "Incorrect movie index entry at offset $offset in $File"
            }
            $offset += 8 + $size + ($size -band 1)
        }
        if ($reader.BaseStream.Position -ne $movie.Length) { throw "Unexpected trailing bytes: $File" }
    } finally { $reader.Dispose() }
}

$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\haul.html") -split '@@TAKES@@'
if ($template.Length -ne 2) { throw 'Expected a single data slot in haul.html' }
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
$haul = @(Read-HaulData (Join-Path $Current 'Haul.csv'))
$over = @(Read-HaulData (Join-Path $Current 'Overload.csv'))
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
$part = "$path.$([Guid]::NewGuid().ToString('N')).part"
$stream = [IO.File]::Open($part,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($template[0])
        $writer.WriteLine('<script type="application/json" id="readings">[[' +
            ($haul -join ',') + '],[' + ($over -join ',') + ']]</script>')
        Write-HaulVideo $writer (Join-Path $Current 'Zhou-haul.avi') $haul.Count
        Write-HaulVideo $writer (Join-Path $Current 'Zhou-haul-overhead.avi') $haul.Count
        Write-HaulVideo $writer (Join-Path $Current 'Zhou-overload.avi') $over.Count
        $writer.Write($template[1])
    } finally { $writer.Dispose() }
    [IO.File]::Move($part,$path)
} finally {
    $stream.Dispose()
    if ([IO.File]::Exists($part)) { [IO.File]::Delete($part) }
}
Get-Item -LiteralPath $path
