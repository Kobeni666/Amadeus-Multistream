<#
.SYNOPSIS
  Finds OBS Studio installations (same logic as installer\setup.iss).

.DESCRIPTION
  1. HKLM\SOFTWARE\OBS Studio (standard installer, 64-bit view)
  2. Steam: HKCU\Software\Valve\Steam\SteamPath + config\libraryfolders.vdf, looking for
     <library>\steamapps\common\OBS Studio\bin\64bit\obs64.exe
  3. Default folders (C:\Program Files\obs-studio)
  A folder counts only if <root>\bin\64bit\obs64.exe exists. Duplicates are removed; order =
  priority (registry, Steam, defaults). Portable installs cannot be detected: pass them to the
  installer with /OBSDIR="<folder>".

.EXAMPLE
  .\detect-obs.ps1            # human readable list
  .\detect-obs.ps1 -Json      # [{ "Kind": "...", "Root": "..." }]
  .\detect-obs.ps1 -First     # only the best match (exit code 1 when none)
#>
[CmdletBinding()]
param(
    [switch]$Json,
    [switch]$First
)

$ErrorActionPreference = 'Stop'
$script:found = [System.Collections.Generic.List[object]]::new()

function Add-Install([string]$Root, [string]$Kind) {
    if ([string]::IsNullOrWhiteSpace($Root)) { return }
    $Root = $Root.Trim().Replace('/', '\').TrimEnd('\')
    if (-not (Test-Path -LiteralPath (Join-Path $Root 'bin\64bit\obs64.exe') -PathType Leaf)) { return }
    foreach ($e in $script:found) {
        if ([string]::Equals($e.Root, $Root, [System.StringComparison]::OrdinalIgnoreCase)) { return }
    }
    $script:found.Add([pscustomobject]@{ Kind = $Kind; Root = $Root })
}

function Get-RegistryValue([Microsoft.Win32.RegistryHive]$Hive, [Microsoft.Win32.RegistryView]$View,
                           [string]$SubKey, [string]$Name) {
    try {
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey($Hive, $View)
        try {
            $key = $base.OpenSubKey($SubKey)
            if ($null -eq $key) { return $null }
            try { return $key.GetValue($Name) } finally { $key.Close() }
        } finally { $base.Close() }
    } catch { return $null }
}

# Same tokenizer rules as the installer: first two quoted strings, \\ -> \ and \" -> "
$vdfLine = '^\s*"(?<k>(?:[^"\\]|\\.)*)"\s+"(?<v>(?:[^"\\]|\\.)*)"'
function Read-LibraryFolders([string]$File) {
    if (-not (Test-Path -LiteralPath $File -PathType Leaf)) { return }
    foreach ($line in Get-Content -LiteralPath $File) {
        if ($line -notmatch $vdfLine) { continue }
        $k = $Matches['k']
        $v = $Matches['v'] -replace '\\(.)', '$1'
        if ($k -ieq 'path' -or ($k -match '^\d+$' -and $v -match '^[A-Za-z]:')) {
            Add-Install (Join-Path $v 'steamapps\common\OBS Studio') 'Steam'
        }
    }
}

# 1) standard installer
foreach ($view in 'Registry64', 'Registry32') {
    Add-Install (Get-RegistryValue 'LocalMachine' $view 'SOFTWARE\OBS Studio' '') 'Standard'
}
Add-Install (Get-RegistryValue 'CurrentUser' 'Default' 'SOFTWARE\OBS Studio' '') 'Standard'

# 2) Steam
$steam = Get-RegistryValue 'CurrentUser' 'Default' 'Software\Valve\Steam' 'SteamPath'
if (-not $steam) { $steam = Get-RegistryValue 'LocalMachine' 'Registry32' 'SOFTWARE\Valve\Steam' 'InstallPath' }
if ($steam) {
    $steam = $steam.Replace('/', '\').TrimEnd('\')
    Add-Install (Join-Path $steam 'steamapps\common\OBS Studio') 'Steam'
    Read-LibraryFolders (Join-Path $steam 'config\libraryfolders.vdf')
    Read-LibraryFolders (Join-Path $steam 'steamapps\libraryfolders.vdf')
}

# 3) default folders
$pf = [Environment]::GetEnvironmentVariable('ProgramW6432'); if (-not $pf) { $pf = $env:ProgramFiles }
Add-Install (Join-Path $pf 'obs-studio') 'Default'
Add-Install (Join-Path $pf 'OBS Studio') 'Default'

$result = @($script:found)
if ($First) { $result = @($result | Select-Object -First 1) }

if ($Json) {
    ConvertTo-Json -InputObject $result -Compress
} elseif ($result.Count -eq 0) {
    Write-Host 'No OBS Studio installation detected (OBS Portable needs /OBSDIR).'
} else {
    $result | ForEach-Object { '{0,-9} {1}' -f $_.Kind, $_.Root }
}
if ($result.Count -eq 0) { exit 1 }
