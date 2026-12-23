<#
.SYNOPSIS
    Export a haul, wet-grip, team lift, balance, slip or body contact comparison for offline review.
.EXAMPLE
    .\scripts\export-haul.ps1 -Current out\test-B -OutputFile out\Haul.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Slip -Current out\test-C -OutputFile out\Slip.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Team -Current out\test-D -OutputFile out\Team.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Brace -Current out\test-E -OutputFile out\Brace.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Skid -Current out\test-F -OutputFile out\Skid.html
.EXAMPLE
    .\scripts\export-haul.ps1 -SkidReturn -Current out\test-F -OutputFile out\Skid-return.html
    .\scripts\export-haul.ps1 -Tandem -Current out\test-G -OutputFile out\Tandem.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Protect -Current out\test-H -OutputFile out\Protect.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Contact -Current out\test-I -OutputFile out\Contact.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Balance -Current out\test-J -OutputFile out\Balance.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Torque -Current out\test-K -OutputFile out\Torque.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Muscle -Current out\test-L -OutputFile out\Muscle.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Recovery -Current out\test-M -OutputFile out\Recovery.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Fall -Current out\test-N -OutputFile out\Fall.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Tumble -Current out\test-O -OutputFile out\Tumble.html
.EXAMPLE
    .\scripts\export-haul.ps1 -Rise -Current out\test-P -OutputFile out\Rise.html
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Current,
    [Parameter(Mandatory)][string]$OutputFile,
    [switch]$Slip,
    [switch]$Team,
    [switch]$Brace,
    [switch]$Skid,
    [switch]$Tandem,
    [switch]$Protect,
    [switch]$Contact,
    [switch]$Balance,
    [switch]$Torque,
    [switch]$Muscle,
    [switch]$Recovery,
    [switch]$Fall,
    [switch]$Tumble,
    [switch]$Rise,
    [switch]$SkidReturn
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$modes = @($Team,$Slip,$Brace,$Skid,$SkidReturn,$Tandem,$Protect,$Contact,$Balance,$Torque,$Muscle,$Recovery,$Fall,$Tumble,$Rise)
if (@($modes | Where-Object { $_.IsPresent }).Count -gt 1) { throw 'Select only one comparison.' }

# Never embed an unchecked CSV cell in the page. The row index must be the
# original frame index so missing rows cannot silently shift the graphs.
function Read-HaulData([string]$File, [int]$ExpectedMass, [int[]]$States, [int]$WetSides=0, [switch]$Narrow,
                       [int]$Cloth=0, [int]$Action=0, [int]$Level=0, [int]$Wall=0) {
    $csv = Get-Item -LiteralPath $File
    if ($csv.Length -gt 1MB) { throw "Unexpected telemetry size: $File" }
    $lines = [IO.File]::ReadAllLines($csv.FullName)
    $header = if ($SkidReturn) { 'frame,mass,zhou,lin,base,state' }
        elseif ($Rise) { 'frame,hip,head,travel,speed,energy,support,contacts,box,mask,guard,region,core,fascia,skin,spread,direction,level,strategy,phase,tets,minJ,maxJ,volumeError,palms,feet' }
        elseif ($Tumble) { 'frame,hip,head,travel,speed,energy,support,contacts,box,mask,guard,region,core,fascia,skin,spread,direction,level' }
        elseif ($Fall) { 'frame,grip,force,x,y,hip,palmL,palmR,kneeL,kneeR,feet,guard,deep,fascia,skin,turn,step,fall,error' }
        elseif ($Recovery) { 'frame,event,level,wall,fx,fy,fz,heelL,insideL,outsideL,toesL,heelR,insideR,outsideR,toesR,kneeL,kneeR,armL,armR,stretchL,stretchR,torqueL,torqueR,steps,turn,normal,shear,x,y,speed,error,copX,copY,swing,kPaHeelL,kPaInsideL,kPaOutsideL,kPaToesL,kPaHeelR,kPaInsideR,kPaOutsideR,kPaToesR' }
        elseif ($Muscle) { 'frame,event,fx,fy,fz,pitch,roll,yaw,extensor,flexor,torque,hip,knee,step,drop,error,state' }
        elseif ($Torque) { 'frame,event,force,torque,chest,pelvis,partner,spinA,spinB,ground,error,stepA,stepB,thumb,index,middle,ring,little,palm,normal,other,state' }
        elseif ($Contact) { 'frame,shift0,shift1,pairBefore,pairAfter,selfBefore,selfAfter' }
        elseif ($Balance) { 'frame,cloth,normal,shear,indent,palm,slip,impulse,travel,drop,give,step,state' }
        elseif ($Protect) { 'frame,knee0,palm0,knee1,palm1,assist,base,state' }
        elseif ($Tandem) { 'frame,mass,zhou,lin,base,roll,slide0,slide1,pull0,pull1,state' }
        elseif ($Skid) { 'frame,shoe,travel,normal,gripL,gripR,bottom,bench,state' }
        elseif ($Brace) { 'frame,forward,drop,normal,upward,indent,recoil,state' }
        elseif ($Team) { 'frame,mass,lead,partner,bottom,pitch,support,state' }
        elseif ($Slip) { 'frame,mass,force,gap,tilt,grip,state' }
        else { 'frame,mass,force,height,travel,grip' }
    $solid = $Rise -and $lines[0] -ceq ($header+',bodyTets,bodyMinJ,bodyMaxJ,bodyError,clothSites,clothIndent,clothSlip,kneeMoment,elbowMoment')
    if ($solid) { $header=$lines[0] }
    $format = '^-?[0-9]+(,-?[0-9]+){' + ($header.Split(',').Length-1) + '}$'
    if ($lines.Length -lt 2 -or $lines.Length -gt 1441 -or
        $lines[0] -cne $header) {
        throw "Expected 1 to 1440 rows with the studio telemetry header: $File"
    }
    $stage = 0
    $leadSlide = $peerSlide = 0
    $slipDistance = $impulse = 0
    $indent = $palm = 0
    $touched = 0
    for ($i = 1; $i -lt $lines.Length; $i++) {
        if ($lines[$i] -notmatch $format) {
            throw "Invalid number or column count in row $i of $File"
        }
        $row = [int[]]($lines[$i] -split ',')
        if ($Tumble -or $Rise) {
            if ($Rise) {
                if ($solid -and (($row[26..34] -lt 0).Count -or $row[26] -ne 6528 -or
                    $row[27] -le 0 -or $row[27] -gt $row[28] -or $row[28] -gt 15000 -or
                    $row[29] -gt 10000 -or $row[30] -gt 4608 -or $row[31] -gt 3200 -or
                    $row[32] -gt 13000 -or ($row[33..34] -gt 200000).Count -or
                    ($i -le 73 -and ($row[33] -or $row[34])))) {
                    throw "Invalid body volume, cloth or motor reading in row $i of $File"
                }
                if ($i -eq 1) { $phase=0; $path=0 }
                if ($i -eq 74) { $path=$row[18] }
                if (($row[18..25] -lt 0).Count -or $row[18] -ne $path -or
                    ($i -le 73 -and $row[19]) -or ($i -gt 73 -and ($path -lt 1 -or $path -gt 3)) -or
                    $row[19] -lt $phase -or $row[19] -gt $phase+1 -or $row[19] -gt 5 -or
                    $row[20] -gt 7296 -or ($row[20] % 384) -or $row[21] -le 0 -or
                    $row[21] -gt 10000 -or $row[22] -lt 10000 -or $row[22] -gt 15000 -or
                    $row[23] -gt 20000 -or ($row[24..25] -gt 100000).Count) {
                    throw "Invalid righting stage, tetrahedra or load in row $i of $File"
                }
                $phase=$row[19]
            }
            if ($i -eq 1) { $region=$row[11] }
            $bits=0
            for ($bit=0; $bit -lt 19; $bit++) { if ($row[9] -band (1 -shl $bit)) { $bits++ } }
            if ($row[0] -ne $i-1 -or $row[16] -ne $Action -or $row[17] -ne 3 -or
                $row[11] -ne $region -or $region -gt 14 -or $row[10] -gt 1000 -or
                $row[9] -gt 524287 -or $bits -ne $row[7] -or $row[8] -gt $bits -or
                ($row[1..2+4..5+7..17] -lt 0).Count -or ($row[12..15] -gt 40000).Count -or
                ($row[1..6] -gt 100000).Count -or $row[6] -lt -10000 -or $row[3] -lt -10000) {
                throw "Invalid drop data in row $i of $File"
            }
            if ($row[8]) { $touched=1 }
            if ($row[7] -gt 4) { $stage=1 }
        } elseif ($Fall) {
            $hands = $row[6]+$row[7]
            $knees = $row[8]+$row[9]
            $mu = if ($WetSides) { 58 } else { 720 }
            if ($row[0] -ne $i-1 -or $row[1] -ne $mu -or
                ($row[2..18] -lt -30000).Count -or ($row[2..18] -gt 30000).Count -or
                ($row[5..11+16..18] -lt 0).Count -or $row[2] -lt 0 -or
                $row[11] -gt 1000 -or $row[16] -gt 4 -or $row[18] -gt 100 -or
                $row[17] -lt $stage -or $row[17] -gt $stage+1 -or $row[17] -gt 4*$WetSides -or
                (($hands -or $knees) -and ($row[17] -lt 2 -or $row[17] -gt 3)) -or
                ($knees -and !$touched -and !$hands) -or $row[10] -le 0) {
                throw "Invalid protective contact in row $i of $File"
            }
            if ($hands) { $touched = $touched -bor 1 }
            if ($knees) { $touched = $touched -bor 2 }
            $stage = $row[17]
        } elseif ($Recovery) {
            $support = ($row[7..14] | Measure-Object -Sum).Sum
            if ($i -eq 1) { $resting = $support }
            if ($row[0] -ne $i-1 -or $row[1] -ne $Action -or $row[2] -ne $Level -or $row[3] -ne $Wall -or
                ($row[4..41] -gt 20000).Count -or ($row[4..41] -lt -20000).Count -or
                ($row[7..20+34..41] -lt 0).Count -or ($row[34..41] -gt 1500).Count -or
                $support -lt 30 -or $support -gt 2400 -or
                $row[33] -lt 0 -or $row[33] -gt 2 -or
                ($row[33] -eq 1 -and ($row[7..10+34..37] -ne 0).Count) -or
                ($row[33] -eq 2 -and ($row[11..14+38..41] -ne 0).Count) -or
                $row[23] -lt $stage -or $row[23] -gt $stage+1 -or $row[23] -gt 4 -or
                $row[25] -lt 0 -or $row[25] -gt 1800*$Wall -or [math]::Abs($row[26]) -gt 1+.54*$row[25] -or
                $row[29] -lt 0 -or $row[30] -lt 0 -or $row[30] -gt 100) {
                throw "Invalid support or step in row $i of $File"
            }
            $stage = $row[23]
            if ($row[25]) { $touched = 1 }
        } elseif ($Muscle) {
            $force = [double]$row[2]*$row[2] + [double]$row[3]*$row[3]
            if ($row[0] -ne $i-1 -or $row[1] -ne $ExpectedMass -or
                $row[2] -lt 0 -or $row[3] -gt 0 -or $force -gt 1361*1361 -or
                [math]::Abs([double]$row[4]) -gt 1+.55*[math]::Sqrt($force) -or
                ($row[16] -ne 3 -and ($force -or $row[4])) -or
                ($row[5..7] -lt -900).Count -or ($row[5..7] -gt 900).Count -or
                ($row[8,9,11,12] -lt 0).Count -or ($row[8,9,11,12] -gt 1000).Count -or
                [math]::Abs([double]$row[10]) -gt 820 -or
                $row[13] -lt 0 -or $row[13] -gt 232 -or $row[14] -lt -5 -or $row[14] -gt 200 -or
                $row[15] -lt $touched -or $row[15] -gt 100) {
                throw "Invalid push or motor reading in row $i of $File"
            }
            $touched = $row[15]
        } elseif ($Torque) {
            $sum = 0.0
            foreach ($k in 13..18) {
                if ($row[$k] -lt 0 -or $row[$k] -gt 1020) { throw "Invalid pad in row $i of $File" }
                $sum += $row[$k]
            }
            if ($row[0] -ne $i-1 -or $row[1] -ne $ExpectedMass -or
                [math]::Abs($sum-$row[19]) -gt 3 -or $row[19] -lt 0 -or $row[20] -lt 0 -or $row[20] -gt 2540 -or
                [math]::Abs([double]$row[7]+$row[8]-$row[9]) -gt 2 -or
                $row[10] -lt 0 -or $row[10] -gt 100 -or
                ($row[21] -ne 3 -and ($row[19] -or $row[20] -or $row[2] -or $row[3])) -or
                ($row[1] -eq 2 -and ($row[2] -gt 0 -or -$row[2] -gt .55*($row[19]+$row[20])+2)) -or
                ($row[1] -ne 2 -and [math]::Abs($row[2]-$row[19]-$row[20]) -gt 1)) {
                throw "Inconsistent torque or force in row $i of $File"
            }
        } elseif ($Balance) {
            $mu = if ($Cloth -eq 1) { .115 } else { .55 }
            if ($row[0] -ne $i-1 -or $row[1] -ne $Cloth -or
                $row[2] -lt 0 -or $row[2] -gt 320 -or [math]::Abs([double]$row[3]) -gt 1+$mu*$row[2] -or
                ($row[12] -ne 4 -and ($row[2] -or $row[3])) -or
                ($row[12] -gt 4 -and ($row[4] -gt $indent -or $row[5] -gt $palm)) -or
                $row[4] -lt 0 -or $row[4] -gt 135 -or $row[5] -lt 0 -or $row[5] -gt 45 -or
                $row[6] -lt $slipDistance -or $row[6] -gt 350 -or
                $row[7] -lt $impulse -or $row[7] -gt 2200 -or
                $row[8] -lt -20 -or $row[8] -gt 500 -or $row[9] -lt -20 -or $row[9] -gt 300 -or
                $row[10] -lt -50 -or $row[10] -gt 160 -or $row[11] -lt 0 -or $row[11] -gt 240 -or
                (($Cloth -eq 2 -or $row[12] -lt 4) -and ($row[2..7+10..11] -ne 0).Count)) {
                throw "Invalid balance reading in row $i of $File"
            }
            $slipDistance = $row[6]
            $impulse = $row[7]
            $indent = $row[4]
            $palm = $row[5]
            if ($row[2] -and $row[4] -and $row[5]) { $touched = 1 }
        } elseif ($Contact) {
            if ($row[0] -ne $i-1 -or $row[1] -gt 85 -or $row[2] -gt 85 -or
                ($row[1..6] -lt 0).Count -or ($row[3..6] -gt 300).Count -or
                ((!$Narrow -or $i -eq 1 -or $i -eq $lines.Length-1) -and
                    ($row[1] -or $row[2] -or $row[3] -or $row[4]))) {
                throw "Invalid body contact in row $i of $File"
            }
            for ($j=1; $j -le 3; $j++) {
                if ($row[$j]) { $touched = $touched -bor (1 -shl ($j-1)) }
            }
        } elseif ($Protect) {
            $state = $row[7]
            if ($row[0] -ne $i-1 -or $row[6] -lt 0 -or $row[6] -gt 1250 -or
                ($state -ge 3 -and $row[6]) -or ($state -eq 1 -and !$row[6]) -or
                ($WetSides -ne 2 -and ($row[3] -or $row[4])) -or
                $row[5] -lt 0 -or $row[5] -gt 180 -or
                ($row[5] -and ($state -notin 6,7 -or $States -notcontains 6))) {
                throw "Invalid floor or partner reaction in row $i of $File"
            }
            for ($j=1; $j -le 4; $j++) {
                $limit = if ($j % 2) { 650 } else { 180 }
                if ($row[$j] -lt 0 -or $row[$j] -gt $limit -or ($row[$j] -and $state -notin 5,6)) {
                    throw "Invalid knee or palm contact in row $i of $File"
                }
                if ($row[$j]) { $touched = $touched -bor (1 -shl ($j-1)) }
            }
            if ($row[5] -and $state -eq 6) { $touched = $touched -bor 16 }
        } elseif ($Tandem) {
            if ($row[0] -ne $i-1 -or $row[1] -ne $ExpectedMass -or
                $row[2] -lt 0 -or $row[2] -gt 350 -or $row[3] -lt 0 -or $row[3] -gt 350 -or
                $row[4] -lt 0 -or $row[4] -gt 1250 -or $row[5] -lt -185 -or $row[5] -gt 185 -or
                $row[6] -lt $leadSlide -or $row[6] -gt 300 -or $row[7] -lt $peerSlide -or $row[7] -gt 300 -or
                $row[8] -lt -500 -or $row[8] -gt 500 -or $row[9] -lt -500 -or $row[9] -gt 500 -or
                ($row[10] -lt 3 -and $stage -le 3 -and ($row[6] -or $row[7]))) {
                throw "Invalid tandem contact in row $i of $File"
            }
            $leadSlide = $row[6]
            $peerSlide = $row[7]
            if ($i -eq $lines.Length-1) {
                $height = if ($States[-1] -eq 6) { 0 } else { 800 }
                if ($row[4] -ne $height -or $row[2] -or $row[3] -or
                    (($WetSides -ge 1) -ne ($leadSlide -gt 0)) -or
                    (($WetSides -eq 2) -ne ($peerSlide -gt 0))) { throw "Unexpected tandem ending in $File" }
            }
        } elseif ($SkidReturn) {
            if ($row[0] -ne $i-1 -or $row[1] -ne $ExpectedMass -or $row[2] -lt 0 -or
                $row[2] -gt 350 -or $row[3] -lt 0 -or $row[3] -gt 350 -or
                $row[4] -lt -5 -or $row[4] -gt 1300 -or ($row[5] -lt 6 -and $row[3])) {
                throw "Invalid continuous take in row $i of $File"
            }
        } elseif ($Skid) {
            if ($row[0] -ne $i-1 -or $row[1] -lt 0 -or $row[1] -gt 500 -or
                $row[2] -lt -50 -or $row[2] -gt 500 -or $row[3] -lt 0 -or $row[3] -gt 500 -or
                $row[4] -lt 0 -or $row[4] -gt 350 -or $row[5] -lt 0 -or $row[5] -gt 350 -or
                $row[6] -lt 0 -or $row[6] -gt 1300 -or $row[7] -lt 0 -or $row[7] -gt 112 -or
                ($row[8] -in 4,5,6,7 -and ($row[4] -or $row[5])) -or
                ($row[7] -and ($row[3] -or $row[8] -ne 6))) {
                throw "Invalid skid reading in row $i of $File"
            }
        } elseif ($Brace) {
            if ($row[0] -ne $i-1 -or $row[1] -lt 0 -or $row[1] -gt 500 -or
                $row[2] -lt 0 -or $row[2] -gt 300 -or $row[3] -lt 0 -or $row[3] -gt 500 -or
                $row[4] -lt 0 -or $row[4] -gt 1+.55*$row[3] -or $row[5] -lt 0 -or $row[5] -gt 110 -or
                $row[6] -lt -30 -or $row[6] -gt 200 -or
                ($row[7] -ne 4 -and ($row[3] -or $row[4])) -or
                ($row[7] -eq 5 -and $row[5] -gt $indent) -or
                ($row[7] -notin 4,5 -and $row[5]) -or
                ($States -notcontains 4 -and $row[6])) {
                throw "Invalid contact data in row $i of $File"
            }
            # A released sleeve recovers more slowly than the force falls.
            $indent = $row[5]
        } elseif ($row[0] -ne $i-1 -or $row[1] -ne $ExpectedMass -or
            $row[2] -lt 0 -or
            (!$Team -and ($row[5] -lt 0 -or $row[5] -gt 100)) -or
            ($Slip -and $row[3] -lt 0) -or
            ($Team -and ($row[3] -lt 0 -or $row[4] -lt 0 -or $row[6] -lt 0 -or
                         $row[5] -lt -185 -or $row[5] -gt 185))) {
            throw "Invalid telemetry in row $i of $File"
        }
        # Reject a swapped or incomplete comparison before writing any frames.
        if ($States -and ($stage -eq 0 -or $row[-1] -ne $States[$stage-1])) {
            if ($stage -ge $States.Length -or $row[-1] -ne $States[$stage]) {
                throw "Unexpected grip sequence in row $i of $File"
            }
            $stage++
        }
        '[' + ($row -join ',') + ']'
    }
    if ($States -and $stage -ne $States.Length) { throw "Incomplete grip sequence in $File" }
    if ($Rise -and ($lines.Length -ne 170 -or $phase -ne 5 -or $row[2] -lt 1250 -or
        $row[25] -le 0 -or $touched -ne $Wall -or !$stage)) {
        throw "Incomplete rise or unsupported standing pose in $File"
    }
    if ($Tumble -and ($touched -ne $Wall -or !$stage -or $lines.Length -ne 74)) {
        throw "Incomplete drop or incorrect obstacle in $File"
    }
    if ($Fall -and ($stage -ne 4*$WetSides -or $touched -ne 3*$WetSides -or $hands -or $knees -or $row[11])) {
        throw "Incomplete fall or recovery in $File"
    }
    if ($Recovery -and ($Wall -ne $touched -or $row[33] -or $row[29] -or $row[25] -or
        [math]::Abs($resting-$support) -gt 8 -or ($Level -eq 3 -and $stage -lt 2) -or
        ($Level -eq 1 -and $stage -ne 0))) {
        throw "Incomplete recovery in $File"
    }
    if ($Narrow -and $touched -ne 7) { throw "Missing side step or contact in $File" }
    if ($Balance -and $Cloth -ne 2 -and (!$touched -or !$impulse -or !$slipDistance)) {
        throw "Incomplete palm contact in $File"
    }
    if ($Protect) {
        $expected = if ($WetSides -eq 2) { 15 } elseif ($States -contains 6) { 19 } else { 3 }
        if ($touched -ne $expected) { throw "Missing contact in $File" }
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

$page = if ($Tumble -or $Rise) { 'tumble.html' } elseif ($Recovery -or $Fall) { 'recovery.html' } elseif ($Muscle) { 'muscle.html' } else { 'haul.html' }
$template = [IO.File]::ReadAllText("$PSScriptRoot\..\docs\$page") -split '@@TAKES@@'
if ($template.Length -ne 2) { throw "Expected a single data slot in $page" }
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputFile)
if (Test-Path -LiteralPath $path) { throw "Output already exists: $path" }
if ($Tumble -or $Rise) {
    $names = @('Drop-front','Drop-back','Drop-left','Drop-right','Drop-panel','Drop-detail','Drop-body')
    if ($Rise) { $names = $names -replace '^Drop-', 'Rise-' }
    $trials = @()
    for ($i=0; $i -lt 5; $i++) {
        $trial = @(Read-HaulData (Join-Path $Current ($names[$i]+'.csv')) -Action ($i%4) -Wall ([int]($i -eq 4)))
        if ($i -and $trial[0].Split(',').Length -ne $trials[0][0].Split(',').Length) {
            throw 'Cannot mix legacy and coupled-body recordings in a comparison'
        }
        $trials += ,$trial
    }
    $haul = $trials[0]
    $over = $trials[1]
    $tail = ''
    for ($i=2; $i -lt 5; $i++) { $tail += ',[' + ($trials[$i] -join ',') + ']' }
    $counts = @($haul.Count)*$names.Count
} elseif ($Fall) {
    $names = @('Fall-dry','Fall-wet','Fall-hands','Fall-muscles')
    $haul = @(Read-HaulData (Join-Path $Current 'Fall-dry.csv'))
    $over = @(Read-HaulData (Join-Path $Current 'Fall-wet.csv') -WetSides 1)
    if ($haul.Count -ne $over.Count) { throw 'Unequal fall take lengths.' }
    for ($i=0; $i -lt $haul.Count; $i++) {
        $a = $haul[$i].Split(',')
        $b = $over[$i].Split(',')
        if ($a[2] -ne $b[2] -or ($b[17] -eq '0' -and ($a[3..16] -join ',') -ne ($b[3..16] -join ','))) {
            throw "Different impulse or pre-slip motion at frame $i"
        }
    }
    $tail = ''
    $counts = @($haul.Count)*$names.Count
} elseif ($Recovery) {
    $names = @('Step-push-light','Step-push-medium','Step-push',
               'Step-pull-light','Step-pull-medium','Step-pull',
               'Step-hit-light','Step-hit-medium','Step-hit','Step-wall','Step-hand')
    $trials = @()
    # The hand close-up is another camera on the same wall performance.
    for ($i=0; $i -lt 10; $i++) {
        $eventCode = [math]::Min(3,1+[math]::Floor($i/3))
        $effort = if ($i -eq 9) { 3 } else { 1+$i%3 }
        $trial = @(Read-HaulData (Join-Path $Current ($names[$i]+'.csv')) -Action $eventCode -Level $effort -Wall ([int]($i -eq 9)))
        if ($i -and $trial.Count -ne $trials[0].Count) { throw 'Unequal recovery take lengths.' }
        $trials += ,$trial
    }
    $haul = $trials[0]
    $over = $trials[1]
    for ($i=0; $i -lt $haul.Count; $i++) {
        $a = $trials[8][$i].Split(',')
        $b = $trials[9][$i].Split(',')
        if (($a[4..6] -join ',') -cne ($b[4..6] -join ',')) {
            throw "Different incoming collision force at frame $i"
        }
    }
    $counts = @($haul.Count)*$names.Count
    $tail = ''
    for ($i=2; $i -lt $trials.Count; $i++) { $tail += ',[' + ($trials[$i] -join ',') + ']' }
} elseif ($Muscle) {
    $names = @('Muscle-react','Muscle-ready','Muscle-react-angle','Muscle-ready-angle')
    $haul = @(Read-HaulData (Join-Path $Current 'Muscle-react.csv') 4 (0..6))
    $over = @(Read-HaulData (Join-Path $Current 'Muscle-ready.csv') 5 (0..6))
    if ($haul.Count -ne $over.Count) { throw 'Expected equal duration push takes.' }
    $prepared = $responded = $loaded = $false
    for ($i=0; $i -lt $haul.Count; $i++) {
        $a = [int[]]($haul[$i].Trim('[]') -split ',')
        $b = [int[]]($over[$i].Trim('[]') -split ',')
        if (($a[2,3,4,16] -join ',') -cne ($b[2,3,4,16] -join ',')) {
            throw "Push force or contact time differs at frame $i"
        }
        if ($a[16] -lt 3) {
            if ($a[8] -or $a[9] -or $b[8] -ne $b[9]) { throw "Unexpected activation at frame $i" }
            if ($b[8] -gt 400) { $prepared = $true }
        }
        if ($a[3] -lt -1000) { $loaded = $true }
        if ($loaded -and $a[9] -gt 0 -and $a[5] -gt 0) { $responded = $true }
    }
    if (!$prepared -or !$responded) { throw 'Missing preparation or response in push comparison.' }
    $tail = ''
    $counts = @($haul.Count,$over.Count,$haul.Count,$over.Count)
} elseif ($Torque) {
    $names = @('Torque-push','Torque-pull','Torque-detail','Torque-hit','Torque-catch')
    $sequence = 0..6
    $haul = @(Read-HaulData (Join-Path $Current 'Torque-push.csv') 1 $sequence)
    $over = @(Read-HaulData (Join-Path $Current 'Torque-pull.csv') 2 $sequence)
    $hit = @(Read-HaulData (Join-Path $Current 'Torque-hit.csv') 3 $sequence)
    $steady = @(Read-HaulData (Join-Path $Current 'Torque-catch.csv') 0 $sequence)
    if ($haul.Count -ne $over.Count -or $haul.Count -ne $hit.Count -or $haul.Count -ne $steady.Count) {
        throw 'Expected synchronized torque takes.'
    }
    $tail = ',[' + ($hit -join ',') + '],"torque",[' + ($steady -join ',') + ']'
    $counts = @($haul.Count,$over.Count,$over.Count,$hit.Count,$steady.Count)
} elseif ($Balance) {
    $names = @('Balance-cloth','Balance-cloth-detail','Balance-slick-detail','Balance-slick','Balance-solo')
    $haul = @(Read-HaulData (Join-Path $Current 'Balance-cloth.csv') 0 @(0,1,2,3,4,5,6,7))
    $over = @(Read-HaulData (Join-Path $Current 'Balance-slick.csv') 0 @(0,1,2,3,4,5,6,7) -Cloth 1)
    $solo = @(Read-HaulData (Join-Path $Current 'Balance-solo.csv') 0 @(0,1,2,6,7) -Cloth 2)
    if ($haul.Count -ne $over.Count -or $haul.Count -ne $solo.Count) { throw 'Expected synchronized balance takes.' }
    $tail = ',[' + ($solo -join ',') + '],"balance"'
    $counts = @($haul.Count,$haul.Count,$over.Count,$over.Count,$solo.Count)
} elseif ($Contact) {
    $names = @('Contact-pass','Contact-raw','Contact-detail','Contact-wide')
    $haul = @(Read-HaulData (Join-Path $Current 'Contact-pass.csv') 0 @() -Narrow)
    $over = @(Read-HaulData (Join-Path $Current 'Contact-wide.csv') 0 @())
    if ($haul.Count -ne 73 -or $over.Count -ne $haul.Count) { throw 'Expected two 73-frame crossings.' }
    $tail = ',null,"contact"'
    $counts = @($haul.Count,$haul.Count,$haul.Count,$over.Count)
} elseif ($Protect) {
    $names = @('Protect-reach','Protect-detail','Protect-solo','Protect-both')
    $haul = @(Read-HaulData (Join-Path $Current 'Protect-reach.csv') 0 @(0,1,2,3,4,5,6,7,8) 1)
    $over = @(Read-HaulData (Join-Path $Current 'Protect-solo.csv') 0 @(0,1,2,3,4,5,7,8) 1)
    $both = @(Read-HaulData (Join-Path $Current 'Protect-both.csv') 0 @(0,1,2,3,4,5,7,8) 2)
    if ($haul.Count -ne $over.Count -or $haul.Count -ne $both.Count) { throw 'Expected synchronized recovery takes.' }
    $tail = ',[' + ($both -join ',') + '],"protect"'
    $counts = @($haul.Count,$haul.Count,$over.Count,$both.Count)
} elseif ($Tandem) {
    $names = @('Tandem-catch','Tandem-careful','Tandem-lower','Tandem-dry')
    $haul = @(Read-HaulData (Join-Path $Current 'Tandem-catch.csv') 24 @(0,1,2,3,4,2,7) 1)
    $over = @(Read-HaulData (Join-Path $Current 'Tandem-careful.csv') 24 @(0,1,2,3,5,6) 1)
    $both = @(Read-HaulData (Join-Path $Current 'Tandem-lower.csv') 24 @(0,1,2,3,5,6) 2)
    $dry = @(Read-HaulData (Join-Path $Current 'Tandem-dry.csv') 24 @(0,1,2,7))
    $tail = ',[' + ($both -join ',') + '],"tandem",[' + ($dry -join ',') + ']'
    $counts = @($haul.Count,$over.Count,$both.Count,$dry.Count)
} elseif ($SkidReturn) {
    $names = @('Skid-return')
    $haul = @(Read-HaulData (Join-Path $Current 'Skid-return.csv') 20 @(0,1,2,3,4,5,6,7,8,9))
    $over = @()
    $tail = ',null,"sequence"'
    $counts = @($haul.Count)
} elseif ($Skid) {
    $names = @('Skid-save','Skid-detail','Skid-solo','Skid-wet','Skid-late')
    $haul = @(Read-HaulData (Join-Path $Current 'Skid-save.csv') 0 @(0,1,2,3,2,8,9,10))
    $over = @(Read-HaulData (Join-Path $Current 'Skid-solo.csv') 0 @(0,1,2,4,5,7,6,7))
    $wet = @(Read-HaulData (Join-Path $Current 'Skid-wet.csv') 0 @(0,1,2,4,5,7))
    $late = @(Read-HaulData (Join-Path $Current 'Skid-late.csv') 0 @(0,1,2,4,5,7,6,7))
    if ($wet.Count -ne $over.Count -or ($late -join ',') -cne ($over -join ',') -or
        $haul.Count -ne $over.Count+120) { throw 'Expected synchronized 24 fps slip comparisons.' }
    $tail = ',[' + ($wet -join ',') + '],"skid",[' + ($late -join ',') + ']'
    $counts = @($haul.Count,$haul.Count,$over.Count,$wet.Count,$late.Count)
} elseif ($Brace) {
    $names = @('Brace-catch','Brace-detail','Brace-solo')
    $haul = @(Read-HaulData (Join-Path $Current 'Brace-catch.csv') 0 @(0,1,2,3,4,5,6,7))
    $over = @(Read-HaulData (Join-Path $Current 'Brace-solo.csv') 0 @(0,1,2,6,7))
    if ($haul.Count -ne $over.Count) { throw 'Expected synchronized balance takes.' }
    $tail = ',null,"brace"'
    $counts = @($haul.Count,$haul.Count,$over.Count)
} elseif ($Team) {
    $names = @('Team-recover','Team-detail','Team-steady')
    $haul = @(Read-HaulData (Join-Path $Current 'Team-recover.csv') 20 @(0,1,2,3,4,5,4,6,7,8,9))
    $over = @(Read-HaulData (Join-Path $Current 'Team-steady.csv') 20 @(0,1,2,3,4,6,7,8,9))
    if ($haul.Count -ne $over.Count) { throw 'Expected synchronized team takes.' }
    $tail = ''
    $counts = @($haul.Count,$haul.Count,$over.Count)
} elseif ($Slip) {
    $names = @('Zhou-drop','Zhou-drop-detail','Zhou-catch','Zhou-dry')
    $haul = @(Read-HaulData (Join-Path $Current 'Zhou-drop.csv') 20 @(0,1,2,3,5,6,7,8))
    $over = @(Read-HaulData (Join-Path $Current 'Zhou-catch.csv') 14 @(0,1,2,3,4,9))
    $dry = @(Read-HaulData (Join-Path $Current 'Zhou-dry.csv') 20 @(0,1,2,9))
    $tail = ',[' + ($dry -join ',') + ']'
    $counts = @($haul.Count,$haul.Count,$over.Count,$dry.Count)
} else {
    $names = @('Zhou-haul','Zhou-haul-overhead','Zhou-overload')
    $haul = @(Read-HaulData (Join-Path $Current 'Haul.csv') 14)
    $over = @(Read-HaulData (Join-Path $Current 'Overload.csv') 34)
    $tail = ''
    $counts = @($haul.Count,$haul.Count,$over.Count)
}
[void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
$part = "$path.$([Guid]::NewGuid().ToString('N')).part"
$stream = [IO.File]::Open($part,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
try {
    $writer = [IO.StreamWriter]::new($stream,[Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($template[0])
        $writer.WriteLine('<script type="application/json" id="readings">[[' +
            ($haul -join ',') + '],[' + ($over -join ',') + ']' + $tail + ']</script>')
        for ($i=0; $i -lt $names.Count; $i++) {
            Write-HaulVideo $writer (Join-Path $Current ($names[$i]+'.avi')) $counts[$i]
        }
        $writer.Write($template[1])
    } finally { $writer.Dispose() }
    [IO.File]::Move($part,$path)
} finally {
    $stream.Dispose()
    if ([IO.File]::Exists($part)) { [IO.File]::Delete($part) }
}
Get-Item -LiteralPath $path
