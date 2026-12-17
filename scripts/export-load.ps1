<#
.SYNOPSIS
    Bundle the full-body, close-up and F2 views of three load simulations into one offline page.
.EXAMPLE
    .\scripts\export-load.ps1 -Current out\test-B -OutputFile out\Load.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# The studio writes one indexed MJPEG stream (native/media.c). Keep each JPEG
# intact, including its tables. No codecs, recompression or temporary image files.
function Write-LoadTake([IO.StreamWriter]$Writer, [string]$File) {
    $movie = Get-Item -LiteralPath $File
    if ($movie.Length -gt 128MB) { throw "Unexpected sample size: $File" }
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($movie.FullName))
    try {
        $h = foreach ($word in 0..55) { $reader.ReadUInt32() }
        if ($h[0] -ne 0x46464952 -or $h[1]+8 -ne $movie.Length -or $h[2] -ne 0x20495641 -or
            $h[12] -ne 120 -or $h[14] -ne 1 -or $h[16] -ne 960 -or $h[17] -ne 540 -or
            $h[27] -ne 0x73646976 -or $h[28] -ne 0x47504a4d -or $h[32] -ne 1 -or
            $h[33] -ne 24 -or $h[35] -ne 120 -or $h[44] -ne 960 -or $h[45] -ne 540 -or
            $h[47] -ne 0x47504a4d -or $h[55] -ne 0x69766f6d) {
            throw "Expected 120 frames of 960 x 540 MJPEG at 24 fps: $File"
        }
        $sizes = [int[]]::new(120)
        for ($i = 0; $i -lt $sizes.Length; $i++) {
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
            $reader.ReadUInt32() -ne $sizes.Length*16) { throw "Invalid movie index: $File" }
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

$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\load.html") -split '@@FRAMES@@'
if ($template.Length -ne 2) { throw 'Expected a single slot for movie data in load.html' }
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
$part = "$path.$([Guid]::NewGuid().ToString('N')).part"
$stream = [IO.File]::Open($part,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($template[0])
        # The player indexes camera first, then canvas, then frame number.
        foreach ($suffix in '', '-detail', '-structure') {
            foreach ($take in 'cup','water','crate') {
                Write-LoadTake $writer (Join-Path $Current "Zhou-${take}${suffix}.avi")
            }
        }
        $writer.Write($template[1])
    } finally { $writer.Dispose() }
    [IO.File]::Move($part,$path)
} finally {
    $stream.Dispose()
    if ([IO.File]::Exists($part)) { [IO.File]::Delete($part) }
}
Get-Item -LiteralPath $path
