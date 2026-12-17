<#
.SYNOPSIS
    Compare fixed neutral turntable frames to the supplied Lin and Zhou portraits.
.DESCRIPTION
    Development check for the five 1254 px portraits and these two
    1280x720 test shots only. Locations of search windows and chin rows are
    marked manually. Recheck them if the crop, pose, or camera changes.
    Percentages use projected eye-to-chin height. Errors are absolute
    differences in percentage points. Blank fields indicate no matching
    reference, or no single value for a contour. EyeSpan is the projected
    horizontal distance between the dark iris centres. LipDrop is the vertical
    distance from their mean row to the closed lip seam. ProfileMAE is the
    mean absolute error of the right-facing outline. This is not an identity
    score. One pixel is about 0.5 percentage points on the 720p frames.
    Values are rounded after calculating errors, so columns may differ by 0.01.
    SideMask is a separate, fixture-specific mismatch percentage for
    dark pixels in the two temple and cheek bands. This includes shadows.
    HairlineMAE measures the vertical position of the dark frontal hair
    boundary above the eyes. Neither check applies to arbitrary hairstyles.
    Optional ReportDirectory writes a new, standalone comparison folder
    from two completed --casting runs, including the actual JPEG frames
    12 through 24 and 146 through 158 of each actor in both versions. Previous
    clay and lighting studies may be archived PNGs or original BMPs.
    Inputs are never modified.
.EXAMPLE
    .\scripts\check-likeness.ps1 | Format-Table -AutoSize
.EXAMPLE
    .\scripts\check-likeness.ps1 -Current out\test-EXAMPLE -Previous out\before-shoulder -FromAvi -Verbose
.EXAMPLE
    .\scripts\check-likeness.ps1 -Actor Lin -Previous out\before-identity -Current out\before-joint -FromAvi
.EXAMPLE
    .\scripts\check-likeness.ps1 -Current out\review -Packaged -IncludeMatch
.EXAMPLE
    .\scripts\check-likeness.ps1 -FromAvi -Previous out\before-shoulder -Current out\test-EXAMPLE -ReportDirectory out\review
#>
[CmdletBinding()]
param(
    [string]$References,
    [string]$Previous,
    [string]$Current,
    [ValidateSet('Lin','Zhou')][string[]]$Actor = @('Lin','Zhou'),
    [switch]$FromAvi,
    [switch]$Packaged,
    [switch]$IncludeMatch,
    [switch]$IncludeHair,
    [string]$ReportDirectory
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (!$References) { $References = "$PSScriptRoot\..\out" }
if (!$Previous) { $Previous = "$PSScriptRoot\..\out\before-shoulder" }
if (!$Current) { $Current = "$PSScriptRoot\..\out" }
if ($Packaged -and $FromAvi) { throw 'The portable package contains extracted frames only.' }
if ($ReportDirectory -and !$FromAvi) { throw 'ReportDirectory requires -FromAvi.' }
if ($Packaged) { $References = $Previous = $Current }
Add-Type -AssemblyName System.Drawing

# Only for the single-stream MJPEG layout emitted by native/media.c.
function Read-MovieFrame([string]$File, [int]$Frame) {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead((Resolve-Path -LiteralPath $File).Path))
    try {
        $stream = $reader.BaseStream
        $stream.Position = 220
        if ($reader.ReadUInt32() -ne 0x69766f6d) { throw "Missing movi marker in $File" }
        for ($i = 0; $i -le $Frame; $i++) {
            if ($reader.ReadUInt32() -ne 0x63643030) { throw "Expected 00dc at frame $i in $File" }
            $n = $reader.ReadInt32()
            if ($n -lt 1 -or $n -gt 16777216 -or $stream.Position + $n -gt $stream.Length) {
                throw "Invalid frame size at frame $i in $File"
            }
            if ($i -eq $Frame) {
                $data = $reader.ReadBytes($n)
                if ($n -lt 4 -or $data[0] -ne 255 -or $data[1] -ne 216 -or
                    $data[-2] -ne 255 -or $data[-1] -ne 217) { throw "Invalid JPEG at frame $i in $File" }
                return ,$data
            }
            $stream.Position += $n + ($n -band 1)
        }
    } finally { $reader.Dispose() }
}

# Measure the dark area twice. The narrower lower pass limits bias from
# eyelashes, the dark upper lid, and the outer corners of the eye.
function Measure-Iris($Image, [int]$X, [int]$Y, [int]$Radius) {
    $half = 2 * $Radius
    $top = $Y - $Radius
    $bottom = $Y + $Radius
    for ($pass = 0; $pass -le 1; $pass++) {
        $mass = 0.0
        $mx = 0.0
        $my = 0.0
        for ($i = $X - $half; $i -le $X + $half; $i++) {
            for ($j = $top; $j -le $bottom; $j++) {
                $c = $Image.GetPixel($i, $j)
                $weight = 90 - (2 * $c.R + 3 * $c.G + $c.B) / 6
                if ($weight -le 0) { continue }
                $mass += $weight
                $mx += $weight * $i
                $my += $weight * $j
            }
        }
        if ($mass -lt 2 * $Radius * $Radius) { throw "Insufficient iris contrast near ($X,$Y)" }
        $X = [int]($mx / $mass)
        $half = [int](1.2 * $Radius)
        $top = [int]($my / $mass + 0.10 * $Radius)
        $bottom = [int]($my / $mass + 0.64 * $Radius)
    }
    [pscustomobject]@{ X = $mx / $mass; Y = $my / $mass }
}

function Measure-Landmarks($Image, [int]$Left, [int]$Right, [int]$Eye, [int]$Chin, [int]$Radius) {
    $a = Measure-Iris $Image $Left $Eye $Radius
    $b = Measure-Iris $Image $Right $Eye $Radius
    $eyeRow = ($a.Y + $b.Y) / 2
    $height = $Chin - $eyeRow
    $mid = [int](($a.X + $b.X) / 2)
    $width = [int](0.07 * $height)
    # For these neutral expressions the lip seam is a narrow green-channel minimum.
    $top = [int]($eyeRow + 0.54 * $height)
    $bottom = [int]($eyeRow + 0.70 * $height)
    $min = [int]::MaxValue
    $max = 0
    $lip = 0
    for ($y = $top; $y -le $bottom; $y++) {
        $sum = 0
        for ($x = $mid - $width; $x -le $mid + $width; $x++) {
            $sum += $Image.GetPixel($x, $y).G
        }
        if ($sum -lt $min) { $min = $sum; $lip = $y }
        if ($sum -gt $max) { $max = $sum }
    }
    if ($lip -eq $top -or $lip -eq $bottom -or $max - $min -lt 15 * (2 * $width + 1)) {
        throw "Cannot isolate neutral lip seam near x=$mid"
    }
    Write-Verbose ('Eyes ({0:F1},{1:F1}) ({2:F1},{3:F1}), lip y={4}, marked chin y={5}' -f
        $a.X, $a.Y, $b.X, $b.Y, $lip, $Chin)
    [pscustomobject]@{
        EyeSpan = 100 * ($b.X - $a.X) / $height
        LipDrop = 100 * ($lip - $eyeRow) / $height
    }
}

# Reproduce the external profile check from docs/NATIVE.md independently
# of the fitting code: 97 rows from 0% to 96%, excluding the under-chin turn.
function Measure-Profile($Image, [int]$Right, [int]$Eye, [int]$Chin, [int]$First, [int]$Last) {
    $height = $Chin - $Eye
    $end = [int]($Eye + 0.96 * $height)
    $raw = [int[]]::new($end + 3)
    for ($y = $First - 2; $y -le $end + 2; $y++) {
        $bg = $Image.GetPixel($Right, $y)
        $run = 0
        for ($x = $Right - 2; $x -gt $Right - $height; $x--) {
            $c = $Image.GetPixel($x, $y)
            $difference = [math]::Abs([int]$bg.R - $c.R) + [math]::Abs([int]$bg.G - $c.G) + [math]::Abs([int]$bg.B - $c.B)
            $red = [int]$c.R - $c.G
            if (($difference -gt 46 -and $red -gt 20) -or ($red - ([int]$bg.R - $bg.G) -gt 20)) {
                $run++
            } else { $run = 0 }
            if ($run -eq 3) { $raw[$y] = $x + 2; break }
        }
        if (!$raw[$y]) { throw "Missing silhouette at row $y" }
    }
    $edge = [int[]]::new($end + 1)
    for ($y = $First; $y -le $end; $y++) {
        # A lash or dark iris can fail the skin-colour test for two
        # adjacent scanlines. Do not translate the whole profile by that gap.
        $window = [int[]]$raw[($y-2)..($y+2)]
        [array]::Sort($window)
        $edge[$y] = $window[2]
    }
    $root = ($edge[$First..$Last] | Measure-Object -Minimum).Minimum
    Write-Verbose "Nasal root x=$root, marked eye y=$Eye and chin y=$Chin"
    for ($i = 0; $i -le 96; $i++) {
        $sample = $edge[[int]($Eye + $height * $i / 100.0)]
        [math]::Round(100 * ($sample - $root) / $height, 2)
    }
}

# A dark-hair mask for these two front-facing fixtures only. Sample
# symmetrically on a grid anchored on the iris midpoint. Skip the central
# face, the eyebrows and the clothes. Report the fraction of cells whose
# foreground classification differs from the portrait.
function Measure-HairMask($Image, [int]$Left, [int]$Right, [int]$Eye, [int]$Chin, [int]$Radius) {
    $a = Measure-Iris $Image $Left $Eye $Radius
    $b = Measure-Iris $Image $Right $Eye $Radius
    $eyeRow = ($a.Y + $b.Y) / 2
    $mid = ($a.X + $b.X) / 2
    $height = $Chin - $eyeRow
    foreach ($side in -1,1) {
        for ($y = -50; $y -le 64; $y+=2) {
            for ($x = 44; $x -le 108; $x+=2) {
                $c = $Image.GetPixel([int]($mid + $side * .01 * $x * $height),[int]($eyeRow + .01 * $y * $height))
                [int]((2 * $c.G + $c.R + $c.B) -lt (4 * 86))
            }
        }
    }
}
function Get-HairError($RefMask, $Mask) {
    $count = 0
    for ($j = 0; $j -lt $RefMask.Count; $j++) { $count += $RefMask[$j] -bxor $Mask[$j] }
    [math]::Round(100 * $count / $RefMask.Count, 2)
}

function Measure-Hairline($Image, [int]$Left, [int]$Right, [int]$Eye, [int]$Chin, [int]$Radius) {
    $a = Measure-Iris $Image $Left $Eye $Radius
    $b = Measure-Iris $Image $Right $Eye $Radius
    $row = ($a.Y + $b.Y) / 2
    $height = $Chin - $row
    $mid = ($a.X + $b.X) / 2
    # Search above the brows from the forehead into the hair. Require
    # a dark band of 3% eye-to-chin height to exclude isolated flyaways.
    for ($column = -36; $column -le 36; $column += 2) {
        $x = [int]($mid + .01 * $column * $height)
        $run = 0
        for ($h = 30; $h -le 95; $h++) {
            $c = $Image.GetPixel($x, [int]($row - .01 * $h * $height))
            if (2 * $c.G + $c.R + $c.B -lt 4 * 86) { $run++ } else { $run = 0 }
            if ($run -eq 3) { $h - 2; break }
        }
        if ($run -lt 3) { throw "No dark hairline in fixture column $column." }
    }
}
function Measure-Sample([string]$Folder, [string]$Actor, [int]$Frame, $Marks, [string]$Photo, [switch]$Hair, [switch]$Hairline) {
    $stream = $null
    $image = $null
    try {
        if ($Photo) {
            $file = Join-Path $Folder $Photo
        } elseif ($FromAvi) {
            $movie = if ($Actor -eq 'Lin') { 'Turntable.avi' } else { 'Zhou.avi' }
            $file = Join-Path $Folder $movie
            $stream = [IO.MemoryStream]::new((Read-MovieFrame $file $Frame), $false)
        } else {
            $file = Join-Path $Folder "$Actor-$Frame.jpg"
        }
        Write-Verbose "$file (fixture frame $Frame)"
        if ($stream) { $image = [Drawing.Bitmap]::FromStream($stream) }
        else { $image = [Drawing.Bitmap]::FromFile((Resolve-Path -LiteralPath $file).Path) }
        $size = if ($Photo) { '1254x1254' } else { '1280x720' }
        if ("$($image.Width)x$($image.Height)" -ne $size) { throw "Expected $size in $file" }
        if ($Hairline) { Measure-Hairline $image @Marks }
        elseif ($Hair) { Measure-HairMask $image @Marks }
        elseif ($Frame -eq 113) { Measure-Profile $image @Marks }
        else { Measure-Landmarks $image @Marks }
    } finally {
        if ($image) { $image.Dispose() }
        if ($stream) { $stream.Dispose() }
    }
}

function Get-ProfileError($Reference, $Sample) {
    $total = 0.0
    if (!$Reference.Count -or $Reference.Count -ne $Sample.Count) { throw 'Inconsistent contour sizes' }
    for ($i = 0; $i -lt $Reference.Count; $i++) { $total += [math]::Abs($Reference[$i] - $Sample[$i]) }
    [math]::Round($total / $Reference.Count, 2)
}

# Front/oblique marks: rough eye centres (left X, right X, row), chin row, search radius.
# Profile marks: background X, eye row, chin row, first and last nasal root rows.
$fixtures = @(
    @('Lin', 0, 'Casting.png', @(540,727,469,804,19), @(585,695,263,458,11)),
    @('Lin', 64, 'Lin-45.png', @(710,860,458,790,19), @(690,765,274,465,11)),
    @('Lin', 113, 'Lin-90.png', @(1040,445,771,435,456), @(856,262,454,253,267)),
    @('Zhou', 0, 'Zhou.png', @(532,747,445,855,21), @(585,695,258,471,11)),
    @('Zhou', 64, '', $null, @(690,765,265,474,11)),
    @('Zhou', 113, 'Zhou-90.png', @(1090,445,855,435,456), @(856,258,460,253,267))
)
foreach ($sample in $fixtures) {
    $name, $frame, $photo, $refMarks, $frameMarks = $sample
    if ($name -notin $Actor) { continue }
    $ref = if ($photo) { Measure-Sample $References $name $frame $refMarks $photo }
    $oldName = if ($Packaged) { "Old-$name" } else { $name }
    $old = Measure-Sample $Previous $oldName $frame $frameMarks
    $new = Measure-Sample $Current $name $frame $frameMarks
    if ($IncludeHair -and $frame -eq 0) {
        $refMask = Measure-Sample $References $name 0 $refMarks $photo -Hair
        $oldMask = Measure-Sample $Previous $oldName 0 $frameMarks -Hair
        $newMask = Measure-Sample $Current $name 0 $frameMarks -Hair
        [pscustomobject]@{
            Actor = $name; Frame = $frame; Metric = 'SideMask'
            RefPct = $null; OldPct = $null; NewPct = $null
            OldErrPP = (Get-HairError $refMask $oldMask)
            NewErrPP = (Get-HairError $refMask $newMask)
        }
        $refLine = Measure-Sample $References $name 0 $refMarks $photo -Hairline
        $oldLine = Measure-Sample $Previous $oldName 0 $frameMarks -Hairline
        $newLine = Measure-Sample $Current $name 0 $frameMarks -Hairline
        [pscustomobject]@{
            Actor = $name; Frame = $frame; Metric = 'HairlineMAE'
            RefPct = $null; OldPct = $null; NewPct = $null
            OldErrPP = (Get-ProfileError $refLine $oldLine)
            NewErrPP = (Get-ProfileError $refLine $newLine)
        }
    }
    if ($frame -eq 113) {
        [pscustomobject]@{
            Actor = $name; Frame = $frame; Metric = 'ProfileMAE'
            RefPct = $null; OldPct = $null; NewPct = $null
            OldErrPP = (Get-ProfileError $ref $old)
            NewErrPP = (Get-ProfileError $ref $new)
        }
    } else {
        foreach ($key in 'EyeSpan','LipDrop') {
            [pscustomobject]@{
                Actor = $name; Frame = $frame; Metric = $key
                RefPct = $(if ($ref) { [math]::Round($ref.$key, 2) })
                OldPct = [math]::Round($old.$key, 2)
                NewPct = [math]::Round($new.$key, 2)
                OldErrPP = $(if ($ref) { [math]::Round([math]::Abs($old.$key - $ref.$key), 2) })
                NewErrPP = $(if ($ref) { [math]::Round([math]::Abs($new.$key - $ref.$key), 2) })
            }
        }
    }
}
if ($ReportDirectory) {
    # Build a separate report only when explicitly requested. Copy the
    # exact MJPEG bytes, retaining the colour and detail seen in the film.
    if (Test-Path -LiteralPath $ReportDirectory) { throw "Report path already exists: $ReportDirectory" }
    $report = (New-Item -ItemType Directory -Path $ReportDirectory).FullName
    foreach ($file in 'Casting.png','Lin-45.png','Lin-90.png','Zhou.png','Zhou-90.png') {
        Copy-Item -LiteralPath (Join-Path $References $file) -Destination $report
    }
    foreach ($name in 'Lin','Zhou') {
        $film = if ($name -eq 'Lin') { 'Turntable.avi' } else { 'Zhou.avi' }
        $blink = if ($name -eq 'Lin') { 29 } else { 57 }
        $frames = @(0,64,113) + (($blink-4)..($blink+4))
        foreach ($i in $frames) {
            [IO.File]::WriteAllBytes("$report/Old-$name-$i.jpg", (Read-MovieFrame "$Previous/$film" $i))
            [IO.File]::WriteAllBytes("$report/$name-$i.jpg", (Read-MovieFrame "$Current/$film" $i))
        }
        foreach ($i in (12..24)+(146..158)) {
            [IO.File]::WriteAllBytes("$report/Old-$name-acting-$i.jpg", (Read-MovieFrame "$Previous/$name-acting.avi" $i))
            [IO.File]::WriteAllBytes("$report/$name-acting-$i.jpg", (Read-MovieFrame "$Current/$name-acting.avi" $i))
        }
        foreach ($i in 62,166) {
            [IO.File]::WriteAllBytes("$report/$name-acting-$i.jpg", (Read-MovieFrame "$Current/$name-acting.avi" $i))
        }
    }
    foreach ($i in 110,156) {
        [IO.File]::WriteAllBytes("$report/Lin-cafe-$i.jpg", (Read-MovieFrame "$Current/Casting.avi" $i))
    }
    # Keep the full-size, lossless renders. The offline page crops them
    # in-place and always links back to the complete frame.
    function Export-Still([string]$Folder, [string]$Base, [string]$Prefix = '') {
        $destination = Join-Path $report "$Prefix$Base.png"
        $archive = Join-Path $Folder "$Base.png"
        if ($Prefix -and (Test-Path -LiteralPath $archive -PathType Leaf)) {
            Copy-Item -LiteralPath $archive -Destination $destination
            return
        }
        $source = Join-Path $Folder "$Base.bmp"
        $image = [Drawing.Bitmap]::FromFile((Resolve-Path -LiteralPath $source).Path)
        try { $image.Save($destination, [Drawing.Imaging.ImageFormat]::Png) }
        finally { $image.Dispose() }
    }
    Export-Still $Current 'Lin-match'
    Export-Still $Current 'Fit-match'
    foreach ($name in 'Lin','Zhou') {
        Export-Still $Previous "$name-lips" 'Old-'
        foreach ($i in (12..24)+(146..158)) {
            Export-Still $Current "$name-layers-$i"
        }
        foreach ($pose in 'joy','doubt','surprise','sad','relief','left','right','half','closed','lips','lips-clay','lips-light','shift','follow','reverse') {
            Export-Still $Current "$name-$pose"
        }
        $front = if ($name -eq 'Lin') { 'Casting-front' } else { 'Zhou-front' }
        foreach ($base in $front,"$name-clay","$name-light90","$name-light180") {
            Export-Still $Current $base
            Export-Still $Previous $base 'Old-'
        }
    }
    Copy-Item -LiteralPath "$PSScriptRoot/../docs/identity.html" -Destination "$report/Lin-Xia.html"
}
if ($IncludeMatch -and 'Lin' -in $Actor) {
    # Separate still. Never present a change of yaw as an improvement
    # in the same-camera old/new video comparison.
    $file = if ($ReportDirectory) { Resolve-Path -LiteralPath "$report/Lin-match.png" }
            elseif ($FromAvi -and (Test-Path -LiteralPath "$Current/Lin-match.bmp")) { Resolve-Path -LiteralPath "$Current/Lin-match.bmp" }
            else { Resolve-Path -LiteralPath "$Current/Lin-match.png" }
    $image = [Drawing.Bitmap]::FromFile($file.Path)
    try {
        if ($image.Width -ne 640 -or $image.Height -ne 640) { throw 'Expected a 640px square still.' }
        $still = Measure-Landmarks $image 343 420 236 405 9
    } finally { $image.Dispose() }
    $ref = Measure-Sample $References 'Lin' 64 @(710,860,458,790,19) 'Lin-45.png'
    foreach ($key in 'EyeSpan','LipDrop') {
        [pscustomobject]@{
            Actor = 'Lin'; Frame = 'still'; Metric = $key
            RefPct = [math]::Round($ref.$key, 2)
            OldPct = $null; NewPct = [math]::Round($still.$key, 2)
            OldErrPP = $null; NewErrPP = [math]::Round([math]::Abs($still.$key - $ref.$key), 2)
        }
    }
}
