<#
.SYNOPSIS
    Compare two builds of --movement for Lin and Zhou in one offline HTML file.
.EXAMPLE
    .\scripts\export-movement.ps1 -Baseline out\test-A -Current out\test-B -OutputFile out\Movement.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Structure -Current out\test-B -OutputFile out\Structure.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Stride -Current out\test-C -OutputFile out\Stride.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Stride -Current out\test-D -ReferenceTake out\AnatomyMotion -OutputFile out\ActiveMotion.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Forward -Current out\test-E -OutputFile out\Balance.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Walk -Current out\test-F -OutputFile out\IntentWalk.html
.EXAMPLE
    # Use the directory produced by --crossing to compare the original and revised gait.
    .\scripts\export-movement.ps1 -Walk -Current out\test-G -OutputFile out\AdaptiveWalk.html
.EXAMPLE
    # Use the directory produced by --autonomy for side pushes and recovery.
    .\scripts\export-movement.ps1 -Walk -Current out\test-H -OutputFile out\Autonomous.html
.EXAMPLE
    .\scripts\export-movement.ps1 -Stumble -Current out\test-I -OutputFile out\Stumble.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$Baseline,
    [Parameter(Mandatory,ParameterSetName='Anatomy')][switch]$Structure,
    [Parameter(Mandatory,ParameterSetName='Stride')][switch]$Stride,
    [Parameter(Mandatory,ParameterSetName='Forward')][switch]$Forward,
    [Parameter(Mandatory,ParameterSetName='Walk')][switch]$Walk,
    [Parameter(Mandatory,ParameterSetName='Stumble')][switch]$Stumble,
    [Parameter(ParameterSetName='Stride')][string]$ReferenceTake,
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$width = if ($Structure -or $Stride) { 1728 } else { 960 }
$frameCount = if ($Forward) { 291 } else { 168 }

# Read the exact single-stream MJPEG layout written by native/media.c.
# Keep just one compressed frame in memory and retain its original bytes.
function Write-MovementTake([IO.StreamWriter]$Writer, [string]$File, [int]$ExpectedWidth=$width) {
    $movie = Get-Item -LiteralPath $File
    if ($movie.Length -gt 128MB) { throw "Unexpected sample size: $File" }
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead($movie.FullName))
    try {
        $header = foreach ($word in 0..55) { $reader.ReadUInt32() }
        if ($header[0] -ne 0x46464952 -or $header[1]+8 -ne $movie.Length -or
            $header[2] -ne 0x20495641 -or $header[12] -ne $frameCount -or $header[14] -ne 1 -or
            $header[16] -ne $ExpectedWidth -or $header[17] -ne 540 -or $header[28] -ne 0x47504a4d -or
            $header[32] -ne 1 -or $header[33] -ne 24 -or $header[55] -ne 0x69766f6d) {
            throw "Expected $frameCount frames of $ExpectedWidth x 540 MJPEG at 24 fps: $File"
        }
        $sizes = [int[]]::new($frameCount)
        # Each JPEG is inert text. The browser need not compile a large
        # JS array or split a second copy of the entire movie on startup.
        for ($frame = 0; $frame -lt $frameCount; $frame++) {
            if ($reader.ReadUInt32() -ne 0x63643030) { throw "Missing frame $frame in $File" }
            $size = $reader.ReadInt32()
            if ($size -lt 4 -or $size -gt 16MB) { throw "Invalid frame size at $frame in $File" }
            $jpeg = $reader.ReadBytes($size)
            if ($jpeg.Length -ne $size -or $jpeg[0] -ne 255 -or $jpeg[1] -ne 216 -or
                $jpeg[-2] -ne 255 -or $jpeg[-1] -ne 217) { throw "Invalid JPEG at $frame in $File" }
            if ($size -band 1) { [void]$reader.ReadByte() }
            $sizes[$frame] = $size
            $Writer.Write('<script type="application/octet-stream">')
            $Writer.Write([Convert]::ToBase64String($jpeg))
            $Writer.WriteLine('</script>')
        }
        if ($reader.ReadUInt32() -ne 0x31786469 -or $reader.ReadUInt32() -ne $frameCount*16) {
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
    } finally { $reader.Dispose() }
}

$name = if ($Stumble) { 'stumble' } elseif ($Walk) { 'walk' } elseif ($Forward) { 'balance' } elseif ($Stride) { 'stride' } else { 'movement' }
$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\$name.html") -split '@@FRAMES@@'
if ($template.Length -ne 2) { throw "Expected one movie data slot in $name.html" }
if ($Stumble) {
    $lines = Get-Content -LiteralPath (Join-Path $Current 'Stumble.csv') -Encoding UTF8
    $columns = 'frame,phase,push_N,palm_mean_N,vertical_N,head_mm,hip_mm,reach_milli,guard_milli,pant_milli,breath_milli,jaw_milli,lids_milli,skin_um,cheek_um,palm_peak_N'
    $frameCount = $lines.Count-1
    if ($frameCount -lt 180 -or $frameCount -gt 1440 -or $lines[0] -cne $columns) { throw 'Invalid stumble readings' }
    $limits = @(1439,6,1200,4200,99999,2300,1600,1000,1000,1000,1000,1000,1000,9000,2800,4200)
    $phase = 0
    $contact = 0
    $data = for ($i=0; $i -lt $frameCount; $i++) {
        $row = $lines[$i+1].Split(',')
        if ($row.Count -ne $limits.Count -or $row[0] -cne [string]$i) { throw "Invalid stumble frame $i" }
        for ($j=0; $j -lt $limits.Count; $j++) {
            if ($row[$j] -cnotmatch '^(0|[1-9][0-9]{0,4})\z' -or [int]$row[$j] -gt $limits[$j]) {
                throw "Invalid field $j at frame $i"
            }
        }
        if ([int]$row[1] -lt $phase -or [int]$row[1] -gt $phase+1 -or (!$i -and [int]$row[1])) {
            throw "Invalid recovery phase at frame $i"
        }
        $phase = [int]$row[1]
        if ([int]$row[3] -gt [int]$row[15] -or ($phase -in 0,6 -and [int]$row[15]) -or ($phase -and [int]$row[2])) {
            throw "Invalid contact at frame $i"
        }
        $contact += [int]$row[3]
        "[$($lines[$i+1])]"
    }
    if ($phase -ne 6 -or !$contact) { throw 'Incomplete wall contact or recovery' }
    $template[0] = $template[0].Replace('@@DATA@@',($data -join ("," + [Environment]::NewLine)))
} elseif ($Walk) {
    $lines = Get-Content -LiteralPath (Join-Path $Current 'Walk.csv') -Encoding UTF8
    $columns = 'frame,com_x_mm,com_y_mm,com_z_mm,speed_mm_s,left_x_mm,left_y_mm,left_z_mm,right_x_mm,right_y_mm,right_z_mm,left_N,right_N,friction_milli,footfalls,left_quad_N,right_quad_N,pressure_x_mm,pressure_y_mm,left_deg,right_deg'
    $frameCount = $lines.Count-1
    $crossing = $lines[0] -ceq ($columns + ',extra_x_mm,extra_y_mm,free_x_mm,free_y_mm,phase,left_heel_N,left_inner_N,left_outer_N,left_toe_N,right_heel_N,right_inner_N,right_outer_N,right_toe_N,trunk_hip_mrad,blade_delta_mm,left_pitch_mrad,right_pitch_mrad')
    $continuous = $lines[0] -ceq ($columns + ',left_support,left_propel,left_clear,left_brake,left_stabilize,right_support,right_propel,right_clear,right_brake,right_stabilize,left_loss,right_loss,capture_error_mm,correction_mm_s2,trunk_hip_mrad,blade_delta_mm,locomotion,stop_speed_mm_s')
    $autonomy = $lines[0] -ceq ($columns + ',phase,push_x_N,push_y_N,unforced_x_mm,unforced_y_mm,retarget_x_mm,retarget_y_mm,guard_milli,work_milli,breath_milli,swallow_milli,sway_mm,curl_mrad,mass_kg,strength_pct,cadence_pct,endurance_pct,sensed_left_milli,sensed_right_milli,bank_mrad,unforced_bank_mrad,greeting_milli')
    if ($frameCount -lt 2 -or $frameCount -gt 1153 -or (!$autonomy -and !$continuous -and !$crossing -and $lines[0] -cne $columns)) { throw 'Invalid walk readings' }
    $limits = @(1152,17000,17000,2000,3000,17000,17000,1000,17000,17000,1000,4000,4000,1000,48,20000,20000,17000,17000,360,360)
    if ($continuous) { $limits += @(1000,1000,1000,1000,1000,1000,1000,1000,1000,1000,380,380,3000,300,4000,1000,1000,3000) }
    if ($crossing) { $limits += @(6500,6500,6500,6500,2,4000,4000,4000,4000,4000,4000,4000,4000,4000,1000,1000,1000) }
    if ($autonomy) { $limits += @(2,500,500,17000,17000,300,300,1000,1000,1000,1000,100,500,120,130,110,130,3000,3000,1000,1000,1000) }
    $phase = 0
    $step = 0
    $data = for ($i=0; $i -lt $frameCount; $i++) {
        $row = $lines[$i+1].Split(',')
        if ($row.Count -ne $limits.Count -or $row[0] -cne [string]$i) { throw "Invalid walk frame $i" }
        for ($j=0; $j -lt $limits.Count; $j++) {
            if ($row[$j] -cnotmatch '^(0|-?[1-9][0-9]{0,4})$' -or
                (($j -in 3,4,11,12,13,14,15,16 -or ($crossing -and $j -ge 25 -and $j -le 33) -or
                    ($autonomy -and $j -in 21,28,29,30,31,34,35,36,37,38,39,42) -or
                    ($continuous -and $j -ge 21 -and $j -notin 35,36)) -and [int]$row[$j] -lt 0) -or
                [Math]::Abs([int]$row[$j]) -gt $limits[$j]) { throw "Invalid field $j at frame $i" }
        }
        if ([int]$row[14] -lt $step -or [int]$row[14] -gt $step+1 -or
            [int]$row[11]+[int]$row[12] -le 0) { throw "Invalid support at frame $i" }
        $step = [int]$row[14]
        if ($autonomy) {
            if ([int]$row[21] -lt $phase -or [int]$row[21] -gt $phase+1 -or (!$i -and [int]$row[21])) {
                throw "Invalid movement phase at frame $i"
            }
            $phase = [int]$row[21]
            if ($phase -and ([int]$row[22] -or [int]$row[23] -or [Math]::Abs([int]$row[11]+[int]$row[12]-9.81*[int]$row[34]) -gt 1)) {
                throw "Invalid standing force at frame $i"
            }
        }
        if ($crossing) {
            if ([int]$row[25] -lt $phase -or [int]$row[25] -gt $phase+1 -or (!$i -and [int]$row[25])) {
                throw "Invalid crossing phase at frame $i"
            }
            $phase = [int]$row[25]
            for ($foot=0; $foot -lt 2; $foot++) {
                $delta = [int]$row[11+$foot]
                for ($pad=0; $pad -lt 4; $pad++) { $delta -= [int]$row[26+4*$foot+$pad] }
                if ([Math]::Abs($delta) -gt 2) { throw "Foot load mismatch at frame $i" }
            }
        }
        "[$($lines[$i+1])]"
    }
    if ($crossing -and $phase -ne 2) { throw 'Incomplete crossing' }
    if ($autonomy -and $phase -ne 2) { throw 'Incomplete autonomous walk' }
    $template[0] = $template[0].Replace('@@DATA@@',($data -join ("," + [Environment]::NewLine)))
} elseif ($Forward) {
    $lines = Get-Content -LiteralPath (Join-Path $Current 'Balance.csv') -Encoding UTF8
    $columns = 'frame,level,tick,push_N,advance_mm,height_mm,velocity_mm_s,lean_mrad,pressure_mm,left_N,right_N,left_lift_mm,right_lift_mm,steps,activation_permille,left_quad_N,right_quad_N,left_ankle_Nm,right_ankle_Nm'
    if ($lines.Count -ne $frameCount+1 -or $lines[0] -cne $columns) { throw 'Invalid balance readings' }
    $limits = @(290,3,960,2000,900,1400,4000,600,1000,3000,3000,200,200,8,1000,4000,4000,500,500)
    $data = for ($i=0; $i -lt $frameCount; $i++) {
        $row = $lines[$i+1].Split(',')
        if ($row.Count -ne $limits.Count -or $row[0] -cne [string]$i -or
            $row[1] -cne [string](1+[Math]::Floor($i/97)) -or $row[2] -cne [string](10*($i%97))) {
            throw "Mismatched balance frame $i"
        }
        for ($j=0; $j -lt $limits.Count; $j++) {
            if ($row[$j] -cnotmatch '^(0|-?[1-9][0-9]{0,4})$' -or
                ($j -notin 4,6,7,8,17,18 -and [int]$row[$j] -lt 0) -or
                [Math]::Abs([int]$row[$j]) -gt $limits[$j]) { throw "Invalid field $j at frame $i" }
        }
        "[$($lines[$i+1])]"
    }
    $template[0] = $template[0].Replace('@@DATA@@',($data -join ("," + [Environment]::NewLine)))
} elseif ($Stride) {
    $lines = Get-Content -LiteralPath (Join-Path $Current 'Stride.csv') -Encoding UTF8
    $columns = 'frame,speed_mm_s,stance,pace,left_quad,right_quad,right_biceps,slip_um,contact_sites,lumbar_um'
    $extended = $columns + ',left_rectus_N,right_rectus_N,left_gastroc_N,right_gastroc_N,left_knee_Nm,right_knee_Nm,left_ankle_Nm,right_ankle_Nm,left_heel_mBW,right_heel_mBW,left_forefoot_mBW,right_forefoot_mBW'
    $active = $extended + ',pelvis_um,left_knee_um,right_knee_um,left_ankle_um,right_ankle_um,left_elbow_mrad,right_elbow_mrad,left_skin_um,right_skin_um,left_cloth_um,right_cloth_um'
    if ($lines.Count -ne 169 -or $lines[0] -cnotin @($columns,$extended,$active)) { throw 'Invalid stride table' }
    $limits = @(167,20000,3,1000,1000,1000,1000,4001,520,100000)
    if ($lines[0] -cne $columns) { $limits += @(20000,20000,20000,20000,2500,2500,2500,2500,5000,5000,5000,5000) }
    if ($lines[0] -ceq $active) { $limits += @(50000,150000,150000,200000,200000,250,250,50000,50000,50000,50000) }
    if ($ReferenceTake) {
        $prior = Get-FileHash -LiteralPath (Join-Path $ReferenceTake 'Zhou-movement.ehp')
        $now = Get-FileHash -LiteralPath (Join-Path $Current 'Zhou-movement.ehp')
        if ($prior.Hash -ne $now.Hash) { throw 'The two stride takes must use the same project and camera track' }
    }
    $data = for ($i=0; $i -lt 168; $i++) {
        $line = $lines[$i+1]
        $row = $line.Split(',')
        if ($row.Count -ne $limits.Count -or $row[0] -cne [string]$i) { throw "Invalid sample $i" }
        for ($j=0; $j -lt $limits.Count; $j++) {
            $signed = ($j -ge 14 -and $j -le 17) -or $j -in 27,28
            if ($row[$j] -cnotmatch '^(0|-?[1-9][0-9]{0,5})$' -or
                (-not $signed -and [int]$row[$j] -lt 0) -or
                [Math]::Abs([int]$row[$j]) -gt $limits[$j]) { throw "Invalid field $j at frame $i" }
        }
        "[$line]"
    }
    $template[0] = $template[0].Replace('@@DATA@@',($data -join ("," + [Environment]::NewLine)))
} else {
    $mode = if ($Structure) { 'anatomy' } else { 'compare' }
    $template[0] = $template[0].Replace('@@MODE@@',$mode)
}
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
$part = "$path.$([Guid]::NewGuid().ToString('N')).part"
$stream = [IO.File]::Open($part,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($template[0])
        if ($Stumble) {
            Write-MovementTake $writer (Join-Path $Current 'Stumble.avi') 960
        } elseif ($Walk) {
            Write-MovementTake $writer (Join-Path $Current 'Walk.avi') 960
        } elseif ($Forward) {
            Write-MovementTake $writer (Join-Path $Current 'Balance.avi') 640
        } elseif ($Stride) {
            Write-MovementTake $writer (Join-Path $Current 'Zhou-structure.avi')
            if ($ReferenceTake) { Write-MovementTake $writer (Join-Path $ReferenceTake 'Zhou-movement.avi') 960 }
        } else {
            foreach ($actor in 'Lin','Zhou') {
                if ($Structure) {
                    Write-MovementTake $writer (Join-Path $Current "$actor-structure.avi")
                } else {
                    Write-MovementTake $writer (Join-Path $Baseline "$actor-movement.avi")
                    Write-MovementTake $writer (Join-Path $Current "$actor-movement.avi")
                }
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
