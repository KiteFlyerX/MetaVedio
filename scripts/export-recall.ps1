<#
.SYNOPSIS
    Export the two five-second Lin dialogue takes as one offline review page.
.EXAMPLE
    .\scripts\export-recall.ps1 -Current out\test-EXAMPLE -OutputFile out\Recall.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Read the exact single-stream MJPEG layout written by native/media.c.
# Keep just one compressed frame in memory and retain its original bytes.
function Write-RecallTake([IO.StreamWriter]$Writer, [string]$File) {
    $movie = Get-Item -LiteralPath $File
    if ($movie.Length -gt 128MB) { throw "Unexpected sample size: $File" }
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($movie.FullName))
    try {
        $header = foreach ($word in 0..55) { $reader.ReadUInt32() }
        if ($header[0] -ne 0x46464952 -or $header[1]+8 -ne $movie.Length -or
            $header[2] -ne 0x20495641 -or $header[12] -ne 120 -or $header[14] -ne 1 -or
            $header[16] -ne 960 -or $header[17] -ne 540 -or $header[28] -ne 0x47504a4d -or
            $header[32] -ne 1 -or $header[33] -ne 24 -or $header[55] -ne 0x69766f6d) {
            throw "Expected 120 frames of 960 x 540 MJPEG at 24 fps: $File"
        }
        $sizes = [int[]]::new(120)
        $Writer.WriteLine('[')
        for ($frame = 0; $frame -lt 120; $frame++) {
            if ($reader.ReadUInt32() -ne 0x63643030) { throw "Missing frame $frame in $File" }
            $size = $reader.ReadInt32()
            if ($size -lt 4 -or $size -gt 16MB) { throw "Invalid frame size at $frame in $File" }
            $jpeg = $reader.ReadBytes($size)
            if ($jpeg.Length -ne $size -or $jpeg[0] -ne 255 -or $jpeg[1] -ne 216 -or
                $jpeg[-2] -ne 255 -or $jpeg[-1] -ne 217) { throw "Invalid JPEG at $frame in $File" }
            if ($size -band 1) { [void]$reader.ReadByte() }
            $sizes[$frame] = $size
            $Writer.WriteLine("'" + [Convert]::ToBase64String($jpeg) + "',")
        }
        if ($reader.ReadUInt32() -ne 0x31786469 -or $reader.ReadUInt32() -ne 120*16) {
            throw "Invalid movie index: $File"
        }
        $offset = 4
        foreach ($size in $sizes) {
            if ($reader.ReadUInt32() -ne 0x63643030 -or $reader.ReadUInt32() -ne 16 -or
                $reader.ReadUInt32() -ne $offset -or $reader.ReadUInt32() -ne $size) {
                throw "Incorrect movie index entry at offset $offset in $File"
            }
            $offset += 8 + $size + ($size -band 1)
        }
        if ($reader.BaseStream.Position -ne $movie.Length) { throw "Unexpected trailing bytes: $File" }
        $Writer.WriteLine('],')
    } finally { $reader.Dispose() }
}

$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\recall.html") -split '@@FRAMES@@'
if ($template.Length -ne 2) { throw 'Expected a single slot for both takes in recall.html' }
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
$part = "$path.$([Guid]::NewGuid().ToString('N')).part"
$stream = [IO.File]::Open($part,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($template[0])
        Write-RecallTake $writer (Join-Path $Current 'Lin-focus.avi')
        Write-RecallTake $writer (Join-Path $Current 'Lin-memory.avi')
        $writer.Write($template[1])
    } finally { $writer.Dispose() }
    [IO.File]::Move($part,$path)
} finally {
    $stream.Dispose()
    if ([IO.File]::Exists($part)) { [IO.File]::Delete($part) }
}
Get-Item -LiteralPath $path
