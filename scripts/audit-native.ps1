$ErrorActionPreference = 'Stop'
$modules = @(Select-String '^\s+(\S+\.dll)\s*$' -Path imports.txt | ForEach-Object { $_.Matches[0].Groups[1].Value.ToLowerInvariant() })
if (!$modules -or ($modules | Where-Object { $_ -notin 'kernel32.dll','user32.dll','gdi32.dll','comdlg32.dll','advapi32.dll','winhttp.dll' })) {
    throw "Unexpected PE imports: $modules"
}
if (Select-String -Path studio.map -Pattern '(?i)(libcmt|msvcrt|libucrt|vcruntime|libcpmt|ucrtbase)') { throw 'Runtime detected in link map' }
if (!(Select-String -Path studio.map -Pattern '__security_check_cookie')) { throw 'Missing /GS check' }
$allowed = Get-Content -LiteralPath "$PSScriptRoot/../native/imports.allow"
$imports = @(foreach ($line in Get-Content -LiteralPath imports.txt) {
    if ($line -match '^\s+(\w+\.dll)\s*$') {
        $module = $Matches[1]
    } elseif ($line -match '^\s+[A-F0-9]+\s+(\w+)\s*$') {
        "$module!$($Matches[1])"
    }
})
if (!$imports) { throw 'No functions identified in import table' }
$unexpected = $imports | Where-Object { $_ -notin $allowed }
if ($unexpected) { throw "Unreviewed Win32 functions: $unexpected" }
Write-Output "Direct imports: $modules"
