<#
.SYNOPSIS
    Bundle the sample cast's two 10-second MJPEG takes as offline review pages.
    Include the five-second dialogue when Lin-focus.avi is available.
    With -Locks, also export the fixed-camera hair demo from a --locks directory.
    Each HTML file contains the reference photo and all original JPEGs.
.EXAMPLE
    .\scripts\export-audition.ps1 -Current out\test-EXAMPLE -OutputDirectory out\auditions
.EXAMPLE
    # Export just the --locks sample, using the matching cropped reference from --portrait-study-refs.
    .\scripts\export-audition.ps1 -Current out\test-LOCKS -HairPreview out\test-POSE\Reference-1-12345678-0.jpg -OutputDirectory out\turn
#>
[CmdletBinding(DefaultParameterSetName='Cast')]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(ParameterSetName='Cast')][string]$Photos,
    [Parameter(ParameterSetName='Cast')][string]$Locks,
    [Parameter(Mandatory,ParameterSetName='Hair')][string]$HairPreview
)
$ErrorActionPreference = 'Stop'
if (!$Photos) { $Photos = "$PSScriptRoot\..\out" }
$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\audition.html") -split '@@FRAMES@@'
if ($template.Length -ne 2) { throw 'Missing frame slot in the audition template' }
$directory = (New-Item -ItemType Directory -Path $OutputDirectory -ErrorAction Stop).FullName
$films = @('Lin-acting','Zhou-acting')
if (Test-Path -LiteralPath "$Current/Lin-focus.avi" -PathType Leaf) { $films += 'Lin-focus' }
if ($Locks) { $films += 'Lin-hair' }
if ($HairPreview) {
    $films = @('Lin-hair')
    $Locks = $Current
    $preview = Get-Item -LiteralPath $HairPreview
    if ($preview.PSIsContainer -or ($preview.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        $preview.Name -notmatch '^Reference-1-[0-9a-f]{8}-0\.jpg$' -or $preview.Length -lt 64 -or $preview.Length -gt 4MB) {
        throw 'Expected a frontal reference JPEG from actor B'
    }
    $bytes = [IO.File]::ReadAllBytes($preview.FullName)
    if ($bytes[0] -ne 255 -or $bytes[1] -ne 216 -or $bytes[-2] -ne 255 -or $bytes[-1] -ne 217) {
        throw 'Invalid reference JPEG'
    }
    $template[0] = $template[0].Replace('data:image/png;base64,@@PHOTO@@','data:image/jpeg;base64,@@PHOTO@@')
}
foreach ($key in $films) {
    $name = if ($key -eq 'Zhou-acting') { '林舟' } else { '林夏' }
    $image = if ($key -eq 'Zhou-acting') { 'Zhou.png' } else { 'Casting.png' }
    $dir = $Current
    $title = '十秒试镜'
    $count = 240; $width = 1280; $height = 720
    $labels = '欣喜','疑惑','惊讶','难过','释然'
    $points = 0,48,96,144,192
    if ($key -eq 'Lin-focus') {
        $title = '听见呼唤 · 转头与回应'
        $count = 120; $width = 960; $height = 540
        $labels = '移开视线','转头','另一侧来声','回应','停顿'
        $points = 0,15,36,72,108
    } elseif ($key -eq 'Lin-hair') {
        $dir = $Locks
        $title = '固定机位 · 发束运动'
        $count = 72; $width = 960; $height = 540
        $labels = '正面','转身','停住','转回','发梢回落'
        $points = 0,6,18,33,46
    }
    $marks = foreach ($j in 0..($points.Count-1)) {
        '<button data-frame="{0}">{1}</button>' -f $points[$j],$labels[$j]
    }
    $movie = Get-Item -LiteralPath "$dir/$key.avi"
    if ($movie.Length -gt 128MB) { throw "Sample exceeds review size limit: $key" }
    if (!$HairPreview) {
        $png = Get-Item -LiteralPath "$Photos/$image"
        if ($png.Length -gt 16MB) { throw "Photo exceeds review size limit: $key" }
        $bytes = [IO.File]::ReadAllBytes($png.FullName)
    }
    $photo = [Convert]::ToBase64String($bytes)
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($movie.FullName))
    try {
        # Fixed header and frame layout from native/media.c. Only the supplied
        # audition format has these frame numbers and emotion boundaries.
        $header = foreach ($word in 0..55) { $reader.ReadUInt32() }
        if ($header[0] -ne 0x46464952 -or $header[2] -ne 0x20495641 -or
            $header[12] -ne $count -or $header[16] -ne $width -or $header[17] -ne $height -or
            $header[28] -ne 0x47504a4d -or $header[32] -ne 1 -or $header[33] -ne 24 -or
            $header[55] -ne 0x69766f6d) { throw "Unexpected sample format: $movie" }
        $path = Join-Path $directory "$key.html"
        $writer = [IO.StreamWriter]::new("$path.part",$false,[Text.UTF8Encoding]::new($false))
        try {
            $top = $template[0].Replace('@@FILM@@',$key).Replace('@@NAME@@',$name).Replace('@@TITLE@@',$title)
            $top = $top.Replace('@@SIZE@@',"$width × $height").Replace('@@MARKS@@',($marks -join ''))
            $writer.Write($top.Replace('@@PHOTO@@',$photo))
            for ($i = 0; $i -lt $count; $i++) {
                if ($reader.ReadUInt32() -ne 0x63643030) { throw "Missing frame $i in $movie" }
                $size = $reader.ReadInt32()
                if ($size -lt 4 -or $size -gt 16MB) { throw "Invalid frame size at $i in $movie" }
                $jpeg = $reader.ReadBytes($size)
                if ($jpeg.Length -ne $size -or $jpeg[0] -ne 255 -or $jpeg[1] -ne 216 -or
                    $jpeg[-2] -ne 255 -or $jpeg[-1] -ne 217) { throw "Invalid JPEG at $i in $movie" }
                if ($size -band 1) { [void]$reader.ReadByte() }
                $writer.WriteLine("'" + [Convert]::ToBase64String($jpeg) + "',")
            }
            if ($reader.ReadUInt32() -ne 0x31786469) { throw "Missing index: $movie" }
            $writer.Write($template[1])
        } finally { $writer.Dispose() }
        [IO.File]::Move("$path.part",$path)
        Get-Item -LiteralPath $path
    } finally { $reader.Dispose() }
}
