[CmdletBinding()]
param(
    [string]$GamePath,
    [string]$SteamPath,
    [ValidateRange(1,180)][int]$Minutes = 30,
    [string]$ReportPath
)
$ErrorActionPreference = 'Stop'
$PackageRoot = Split-Path -Parent $PSScriptRoot
if (!$ReportPath) { $ReportPath = Join-Path $PackageRoot 'AHGhostCoop-startup-report.txt' }
$Since = (Get-Date).AddMinutes(-$Minutes)
$AppId = '668580'
# Fingerprint of the DLL in the AHGhostCoop-0.12.0 player archive.
$Release0120Dll = '1E597A27B8EB40B56FB4EB796CE49993D837D817A2686F83DE265261E4C57BE4'
$Shipping = 'AtomicHeart\Binaries\Win64\AtomicHeart-Win64-Shipping.exe'
$Report = [Collections.Generic.List[string]]::new()

function Format-AppId([string]$Value) {
    if ($Value -notmatch '^\s*([0-9]{1,10})\s*$') { return 'invalid value' }
    return $Matches[1]
}

function Add-File([string]$Path, [string]$Label, [switch]$Hash) {
    $File = Get-Item -LiteralPath $Path -ErrorAction SilentlyContinue
    if (!$File -or $File.PSIsContainer) { $Report.Add("$Label = missing"); return }
    $Report.Add("$Label = present ($($File.Length) bytes, modified $($File.LastWriteTimeUtc.ToString('u')))")
    if ($Hash) {
        try {
            $Digest = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
            $Report.Add("  SHA256 = $Digest")
            if ($Digest -eq $Release0120Dll) { $Report.Add('  matches AHGhostCoop 0.12.0 player archive DLL') }
        } catch { $Report.Add('  SHA256 unavailable') }
    }
}

function Get-SteamLaunchEvents([string]$Log) {
    $Cutoff = $Since.ToString('yyyy-MM-dd HH:mm:ss', [Globalization.CultureInfo]::InvariantCulture)
    $Tracked = @{}
    foreach ($Line in (Get-Content -LiteralPath $Log -Tail 6000)) {
        if ($Line -notmatch '^\[(?<time>\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2})\]\s+(?<message>.+)$') { continue }
        $Time = $Matches['time']
        $Message = $Matches['message']
        $Recent = [string]::CompareOrdinal($Time, $Cutoff) -ge 0
        $HasGameExe = $Message -match '\bAtomicHeart(?:-Win64-Shipping)?\.exe\b'
        if ($Message -match '^AppID (?<app>\d+) adding PID (?<pid>\d+) as a tracked process\b') {
            $Id = $Matches['app']
            $ProcessId = $Matches['pid']
            if ($Id -ne $AppId -and !$HasGameExe) { continue }
            $Tracked["$Id/$ProcessId"] = $true
            if (!$Recent) { continue }
            $Exe = if ($Message -match '\bAtomicHeart-Win64-Shipping\.exe\b') { 'Shipping exe' }
                   elseif ($HasGameExe) { 'game launcher exe' } else { 'exe unspecified' }
            "$Time AppID $Id tracked PID $ProcessId ($Exe)"
        } elseif ($Message -match '^AppID (?<app>\d+) no longer tracking PID (?<pid>\d+), exit code (?<exit>0x[0-9a-f]+|-?\d+)') {
            $Id = $Matches['app']
            $ProcessId = $Matches['pid']
            $ExitCode = $Matches['exit']
            $WasTracked = $Tracked.ContainsKey("$Id/$ProcessId")
            $Tracked.Remove("$Id/$ProcessId")
            if ($Recent -and ($Id -eq $AppId -or $WasTracked)) {
                "$Time AppID $Id PID $ProcessId exited (code $ExitCode)"
            }
        } elseif ($Recent -and $Message -match '\bV:0000065432\b' -and
                  ($HasGameExe -or $Message -match "\b$AppId\b")) {
            "$Time Atomic Heart launch error V:0000065432"
        }
    }
}

function Add-LogSignals([string]$Path, [string]$Label, [System.Collections.IDictionary]$Signals) {
    $File = Get-Item -LiteralPath $Path -ErrorAction SilentlyContinue
    if (!$File -or $File.PSIsContainer) { $Report.Add("$Label = missing"); return }
    $Recency = if ($File.LastWriteTime -ge $Since) { 'recent' } else { 'older than report window' }
    $Report.Add("$Label = $($File.Length) bytes, modified $($File.LastWriteTimeUtc.ToString('u')) ($Recency)")
    try { $Tail = @(Get-Content -LiteralPath $Path -Tail 3000) } catch { $Report.Add('  log unreadable'); return }
    foreach ($Pattern in $Signals.Keys) {
        $Line = $Tail | Where-Object { $_ -match $Pattern } | Select-Object -Last 1
        if ($Line -and $Line -match $Pattern) {
            $Value = $Signals[$Pattern]
            if ($Matches.ContainsKey('detail')) { $Value += ' ' + $Matches['detail'] }
            $Report.Add("  $Value")
        }
    }
}

if (!$SteamPath) {
    $RegisteredSteam = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
    $ProgramFiles = [Environment]::GetFolderPath('ProgramFilesX86')
    $SteamPath = @($RegisteredSteam, (Join-Path $ProgramFiles 'Steam')) |
        Where-Object { $_ -and (Test-Path -LiteralPath (Join-Path $_ 'steam.exe') -PathType Leaf) } |
        Select-Object -First 1
}
$Libraries = @()
if ($SteamPath -and (Test-Path -LiteralPath $SteamPath -PathType Container)) {
    $Libraries += [IO.Path]::GetFullPath($SteamPath)
    $Vdf = Join-Path $SteamPath 'steamapps\libraryfolders.vdf'
    if (Test-Path -LiteralPath $Vdf -PathType Leaf) {
        foreach ($Line in (Get-Content -LiteralPath $Vdf -ErrorAction SilentlyContinue)) {
            if ($Line -match '^\s*"path"\s+"([^"]+)"') {
                $Libraries += $Matches[1].Replace('\\','\')
            }
        }
    }
}

$SteamGames = @(foreach ($Library in ($Libraries | Select-Object -Unique)) {
    $SteamApps = Join-Path $Library 'steamapps'
    $Manifest = Join-Path $SteamApps "appmanifest_$AppId.acf"
    if (!(Test-Path -LiteralPath $Manifest -PathType Leaf)) { continue }
    $InstallDir = 'Atomic Heart'
    $BuildId = 'unknown'
    foreach ($Line in (Get-Content -LiteralPath $Manifest -ErrorAction SilentlyContinue)) {
        if ($Line -match '^\s*"installdir"\s+"([^"\\/:]+)"' -and $Matches[1] -notin @('.','..')) { $InstallDir = $Matches[1] }
        if ($Line -match '^\s*"buildid"\s+"(\d+)"') { $BuildId = $Matches[1] }
    }
    [pscustomobject]@{ Path = Join-Path (Join-Path $SteamApps 'common') $InstallDir; Build = $BuildId }
})
if (!$GamePath) {
    $Candidates = @(foreach ($Game in $SteamGames) { $Game.Path })
    $Candidates += @(foreach ($Library in $Libraries) { Join-Path $Library 'steamapps\common\Atomic Heart' })
    $Candidates += @($PackageRoot, 'C:\Games\Atomic Heart')
    $GamePath = $Candidates | Where-Object { Test-Path -LiteralPath (Join-Path $_ $Shipping) -PathType Leaf } |
        Select-Object -First 1
    if (!$GamePath -and [Environment]::UserInteractive -and ![Console]::IsInputRedirected) {
        $GamePath = (Read-Host 'Atomic Heart install folder (Enter to skip)').Trim().Trim('"')
    }
}

$Report.Add('AHGhostCoop startup diagnostic / V:0000065432')
$Report.Add("Collected $((Get-Date).ToString('yyyy-MM-dd HH:mm:ss zzz')); last $Minutes minutes")
$Report.Add('')
$Report.Add('[Game and mod files]')
if ($GamePath) {
    $GamePath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($GamePath)
    $Game = $SteamGames | Where-Object { [IO.Path]::GetFullPath($_.Path) -eq $GamePath.TrimEnd('\') } | Select-Object -First 1
    if ($Game) { $Report.Add("Steam manifest $AppId matches selected folder; build ID $($Game.Build)") }
    else { $Report.Add("No Steam manifest $AppId matched selected game folder") }
    Write-Host "Checking game folder: $GamePath"
    $Win64 = Join-Path $GamePath 'AtomicHeart\Binaries\Win64'
    Add-File (Join-Path $GamePath $Shipping) 'Shipping exe'
    Add-File (Join-Path $GamePath 'AtomicHeart.exe') 'Root game launcher'
    Add-File (Join-Path $Win64 'dwmapi.dll') 'UE4SS proxy dwmapi.dll'
    Add-File (Join-Path $Win64 'UE4SS.dll') 'UE4SS.dll' -Hash
    Add-File (Join-Path $Win64 'Mods\AHGhostCoopNative\dlls\main.dll') 'Native mod main.dll' -Hash
    Add-File (Join-Path $Win64 'Mods\AHGhostCoopNative\dlls\AHGhostCoopNative.dll') 'Alternate native DLL filename'
    foreach ($Folder in @(@{ Path = $GamePath; Label = 'game root' }, @{ Path = $Win64; Label = 'Win64' })) {
        foreach ($Name in @('steam_api64.dll','steamclient64.dll')) {
            Add-File (Join-Path $Folder.Path $Name) "$($Folder.Label) / $Name" -Hash
        }
        $AppIdFile = Join-Path $Folder.Path 'steam_appid.txt'
        $Value = 'missing'
        if (Test-Path -LiteralPath $AppIdFile -PathType Leaf) {
            try {
                if ((Get-Item -LiteralPath $AppIdFile).Length -le 64) {
                    $Value = Format-AppId (Get-Content -LiteralPath $AppIdFile -Raw)
                } else { $Value = 'invalid value' }
            } catch { $Value = 'unreadable' }
        }
        $Report.Add("$($Folder.Label) / steam_appid.txt = $Value")
    }
    $Steamworks = Join-Path $GamePath 'Engine\Binaries\ThirdParty\Steamworks'
    foreach ($Version in (Get-ChildItem -LiteralPath $Steamworks -Directory -ErrorAction SilentlyContinue)) {
        if ($Version.Name -notmatch '^Steamv\d+$') { continue }
        Add-File (Join-Path $Version.FullName 'Win64\steam_api64.dll') "Engine Steamworks $($Version.Name) / steam_api64.dll" -Hash
    }
    $ModsTxt = Join-Path $Win64 'Mods\mods.txt'
    $ModLines = @(Get-Content -LiteralPath $ModsTxt -ErrorAction SilentlyContinue)
    foreach ($Name in @('AHGhostCoop','AHGhostCoopNative')) {
        $States = @($ModLines | ForEach-Object { if ($_ -match "^\s*$Name\s*:\s*([01])\b") { $Matches[1] } })
        $Entry = if ($States.Count) { $States -join ', ' } else { 'not found' }
        $EnabledFile = Test-Path -LiteralPath (Join-Path $Win64 "Mods\$Name\enabled.txt") -PathType Leaf
        $Report.Add("$Name in mods.txt = $Entry; enabled.txt present = $EnabledFile")
    }
    $Report.Add('')
    $Report.Add('[Game startup logs]')
    Add-LogSignals (Join-Path $Win64 'UE4SS.log') 'UE4SS.log' ([ordered]@{
        "Starting C\+\+ mod 'AHGhostCoopNative'" = 'UE4SS started native mod'
        "Starting Lua mod 'AHGhostCoop'" = 'UE4SS started Lua mod'
        'Event loop start' = 'UE4SS event loop started'
        'fatal error|unhandled exception|failed to load' = 'UE4SS error marker found'
    })
    Add-LogSignals (Join-Path $Win64 'Mods\AHGhostCoopNative\native.log') 'native.log' ([ordered]@{
        '^AHGhostCoopNative (?<detail>\d+\.\d+\.\d+(?:-preview)?):' = 'Native mod reached Unreal initialization; version'
        'Early Spacewar SDK initialized.*AppID (?<detail>\d+)' = 'Early mod Steam initialization succeeded with AppID'
        'Early Spacewar initialization:' = 'Early mod Steam initialization reported an error'
        'Steam Overlay startup:' = 'Steam initialization during Unreal startup reported an error'
        'Deferred Steam Overlay: AppID (?<detail>\d+)' = 'Deferred mod Steam initialization succeeded with AppID'
        'ConnectToGlobalUser failed' = 'Mod Steam initialization reported ConnectToGlobalUser failed'
        'GameEngine::Tick hooked' = 'Native mod installed GameEngine tick hook'
        'game ready;' = 'Native mod reported game ready'
    })
} else { $Report.Add('Game folder not found; filesystem and mod log checks skipped') }

$Report.Add('')
$Report.Add('[Steam launch]')
foreach ($Scope in @('User','Machine')) {
    foreach ($Key in @('SteamAppId','SteamGameId')) {
        $Value = [Environment]::GetEnvironmentVariable($Key, $Scope)
        if ($Value) { $Report.Add("$Scope $Key override = $(Format-AppId $Value)") }
    }
}
$Report.Add("Steam client running = $([bool](Get-Process -Name steam -ErrorAction SilentlyContinue))")
$Report.Add("Game process running = $([bool](Get-Process -Name AtomicHeart-Win64-Shipping -ErrorAction SilentlyContinue))")
if ($SteamPath) {
    $LaunchLog = Join-Path $SteamPath 'logs\gameprocess_log.txt'
    if (Test-Path -LiteralPath $LaunchLog -PathType Leaf) {
        try {
            $Events = @(Get-SteamLaunchEvents $LaunchLog | Select-Object -Last 30)
            if ($Events.Count) { foreach ($Event in $Events) { $Report.Add($Event) } }
            else { $Report.Add('No matching launch records in the recent Steam log tail') }
        } catch { $Report.Add('Steam gameprocess_log.txt could not be read or parsed') }
    } else { $Report.Add('Steam gameprocess_log.txt is missing') }
} else { $Report.Add('Steam install folder not found') }

$Report.Add('')
$Report.Add('[Windows Application Error events]')
$EventQueryErrors = @()
$CrashFilter = @{LogName='Application'; Id=1000; StartTime=$Since}
$CrashEvents = Get-WinEvent -FilterHashtable $CrashFilter -ErrorAction SilentlyContinue -ErrorVariable EventQueryErrors
$CrashCount = 0
foreach ($Crash in $CrashEvents) {
    $Fields = @{}
    foreach ($Data in ([xml]$Crash.ToXml()).Event.EventData.Data) { $Fields[[string]$Data.Name] = [string]$Data.'#text' }
    if ($Fields['AppName'] -notin @('AtomicHeart.exe','AtomicHeart-Win64-Shipping.exe')) { continue }
    $Module = if ($Fields['ModuleName'] -match '^[a-z0-9_.-]{1,100}$') { $Fields['ModuleName'] } else { 'unknown' }
    $Code = if ($Fields['ExceptionCode'] -match '^(?:0x)?[a-f0-9]{8}$') { $Fields['ExceptionCode'] } else { 'unknown' }
    $Report.Add("$($Crash.TimeCreated.ToString('yyyy-MM-dd HH:mm:ss')) $($Fields['AppName']); module = $Module; exception = $Code")
    if (++$CrashCount -ge 10) { break }
}
if (!$CrashCount) {
    if ($EventQueryErrors | Where-Object { $_.FullyQualifiedErrorId -notlike 'NoMatchingEventsFound,*' }) {
        $Report.Add('Windows Application log could not be fully read')
    } else { $Report.Add('No matching crash events in the report window') }
}

$Report | Set-Content -LiteralPath $ReportPath -Encoding UTF8
Write-Host "Report saved: $ReportPath"
Write-Host 'Attach the report and mention the exact time and launch method for the failed attempt.'
