[CmdletBinding()]
param(
    [ValidateSet('Host','Join')][string]$Role,
    [string]$Name,
    [string]$Room,
    [string]$Server,
    [ValidateSet('LAN','Steam')][string]$Transport='LAN',
    [string]$Lobby,
    [string]$GamePath='C:\Program Files (x86)\Steam\steamapps\common\Atomic Heart'
)
$ErrorActionPreference='Stop'
$Win64=Join-Path $GamePath 'AtomicHeart\Binaries\Win64'
$State=Join-Path $Win64 'Mods\AHGhostCoop\state'
if (!(Test-Path -LiteralPath (Join-Path $Win64 'Mods\AHGhostCoopNative\dlls\main.dll'))) { throw 'Install the native mod first.' }
$Status=Join-Path $State 'gui_status.tsv'
if (!(Test-Path -LiteralPath $Status) -or ((Get-Date)-(Get-Item -LiteralPath $Status).LastWriteTime).TotalSeconds -gt 3) {
    throw 'Start the game, load a save and wait for the Home menu service before using Host/Join.'
}
if (!$Role) { $Role=Read-Host 'Host or Join' }
if ($Role -notin @('Host','Join')) { throw 'Choose Host or Join' }
if ($Transport -eq 'LAN' -and !$Room) { $Room=Read-Host 'Shared room code (4-128 characters)' }
$Address=''
if ($Role -eq 'Join') {
    if ($Transport -eq 'Steam') {
        if (!$Lobby) { $Lobby=Read-Host 'Steam lobby ID' }
        [uint64]$ParsedLobby=0
        if (![uint64]::TryParse($Lobby,[ref]$ParsedLobby) -or !$ParsedLobby) { throw 'Enter a valid numeric lobby ID.' }
        $Address=$Lobby
    } else {
        if (!$Server) { $Server=Read-Host 'Host IPv4 address (optionally :47777)' }
        $Address=$Server
    }
}
foreach ($Value in @($Name,$Room,$Address)) {
    if ($Value.Length -gt 256 -or $Value -match '[\x00-\x1f\x7f]') { throw 'Invalid command field.' }
}
$Verb=$Transport.ToLowerInvariant()+'_'+$(if($Role -eq 'Host'){'host'}else{'join'})
$Text="AHGUI1`t$([guid]::NewGuid().ToString('N'))`t1`t$Verb`t$Name`t$Room`t$Address`n"
$Destination=Join-Path $State 'gui_command.tsv'
$Temporary=$Destination+'.'+[guid]::NewGuid().ToString('N')+'.cmd-tmp'
try {
    [IO.File]::WriteAllText($Temporary,$Text,(New-Object Text.UTF8Encoding($false)))
    Move-Item -LiteralPath $Temporary -Destination $Destination -Force
} finally { if (Test-Path -LiteralPath $Temporary) { Remove-Item -LiteralPath $Temporary } }
Write-Host 'Request sent to the native mod. Check Home for connection status. Closing this window does not stop the session.'
