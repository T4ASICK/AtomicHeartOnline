param(
    [Parameter(Mandatory)][string]$PackageRoot,
    [Parameter(Mandatory)][string]$UE4SSPath
)
$ErrorActionPreference='Stop'
$Temp=Join-Path $env:TEMP ('AHGhostCoop-install-test-'+[guid]::NewGuid().ToString('N'))
$Game=Join-Path $Temp 'SteamLibrary\Atomic Heart'
$Win64=Join-Path $Game 'AtomicHeart\Binaries\Win64'
$Mods=Join-Path $Win64 'Mods'
New-Item -ItemType Directory -Path $Mods -Force | Out-Null
New-Item -ItemType File -Path (Join-Path $Win64 'AtomicHeart-Win64-Shipping.exe') | Out-Null
[IO.File]::WriteAllText((Join-Path $Mods 'mods.txt'),"UnrelatedMod : 1`nAHGhostCoop : 0`n")
function Assert($Value,$Message) { if (!$Value) { throw $Message } }
# Isolate the installer's global running-game guard for this empty fixture only.
function Get-Process { [CmdletBinding()]param([string[]]$Name) }
try {
    $Installer=Join-Path $PackageRoot 'tools\install.ps1'
    $Rejected=$false
    try { & $Installer -GamePath $Game -DryRun } catch {
        $Rejected=$_.Exception.Message.Contains('Install UE4SS for Atomic Heart first')
    }
    Assert $Rejected 'Missing separately installed UE4SS was accepted'
    Assert (!(Test-Path -LiteralPath (Join-Path $Win64 'UE4SS.dll'))) 'Installer supplied UE4SS'
    Assert (!(Test-Path -LiteralPath (Join-Path $Win64 'AHGhostCoopBackups'))) 'Missing UE4SS check wrote files'
    # Simulate the user's separate UE4SS installation; it is not in PackageRoot.
    foreach ($Name in @('UE4SS.dll','UE4SS-settings.ini','MemberVariableLayout.ini','dwmapi.dll','UE4SS_Signatures')) {
        Copy-Item -LiteralPath (Join-Path $UE4SSPath $Name) -Destination $Win64 -Recurse
    }
    $RuntimeHashes=@{}
    foreach ($Name in @('UE4SS.dll','MemberVariableLayout.ini','dwmapi.dll')) {
        $RuntimeHashes[$Name]=(Get-FileHash -LiteralPath (Join-Path $Win64 $Name)).Hash
    }
    foreach ($File in Get-ChildItem -LiteralPath (Join-Path $Win64 'UE4SS_Signatures') -File -Recurse) {
        $Relative=$File.FullName.Substring($Win64.Length+1)
        $RuntimeHashes[$Relative]=(Get-FileHash -LiteralPath $File.FullName).Hash
    }
    $Layout=Join-Path $Win64 'MemberVariableLayout.ini'
    Move-Item -LiteralPath $Layout -Destination ($Layout+'.saved')
    try {
        $Rejected=$false
        try { & $Installer -GamePath $Game -DryRun } catch {
            $Rejected=$_.Exception.Message.Contains('UE4SS installation incomplete')
        }
        Assert $Rejected 'Incomplete UE4SS installation was accepted'
    } finally {
        Move-Item -LiteralPath ($Layout+'.saved') -Destination $Layout
    }
    & $Installer -GamePath $Game -DryRun
    Assert (!(Test-Path -LiteralPath (Join-Path $Mods 'AHGhostCoopNative\dlls\main.dll'))) 'Dry run installed the mod'
    & $Installer -GamePath $Game
    $Bridge=Join-Path $Mods 'AHGhostCoop\bridge'
    Assert (!(Test-Path -LiteralPath (Join-Path $Bridge 'runtime/steam'))) 'Installer copied the Steam SDK'
    Assert (!(Test-Path -LiteralPath (Join-Path $Bridge 'server'))) 'Installer installed a Python bridge'
    Assert (!(Test-Path -LiteralPath (Join-Path $Bridge 'runtime/python'))) 'Installer installed a Python interpreter'
    Assert (!(Test-Path -LiteralPath (Join-Path $Bridge 'runtime.ini'))) 'Installer wrote obsolete Python settings'
    $NavPak=Join-Path $Game 'AtomicHeart\Content\Paks\~mods\AHGhostCoopNavigation_P.pak'
    Assert (Test-Path -LiteralPath $NavPak) 'Navigation widget pak missing'
    $Config=Join-Path $Mods 'AHGhostCoop\settings.ini'
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=procedural_p3')) 'Default procedural model missing'
    [IO.File]::WriteAllText($Config,"[Visual]`nFeetOffset=-91`nMeshYawOffset=-90`n")
    $State=Join-Path $Mods 'AHGhostCoop\state'
    New-Item -ItemType Directory -Path $State -Force | Out-Null
    $Profile=Join-Path $State 'profile.json'
    [IO.File]::WriteAllText($Profile,'{"version":1,"name":"Persistent player"}',[Text.UTF8Encoding]::new($false))
    $ProfileHash=(Get-FileHash -LiteralPath $Profile).Hash
    $LegacySdk=Join-Path $Bridge 'runtime/steam'
    New-Item -ItemType Directory -Path $LegacySdk -Force | Out-Null
    $LegacyFiles=@('steam_api64.dll','ahg_steam_api64.dll','SOURCE.json','Steamworks.NET-LICENSE.txt')
    foreach ($Name in $LegacyFiles) { [IO.File]::WriteAllText((Join-Path $LegacySdk $Name),'old mod SDK') }
    $GameSteamDll=Join-Path $Win64 'steam_api64.dll'
    [IO.File]::WriteAllText($GameSteamDll,'game SDK')
    $Lock=[IO.File]::Open((Join-Path $State 'bridge.lock'),'OpenOrCreate','ReadWrite','ReadWrite')
    $Lock.WriteByte(48)
    $Lock.Lock(0,1)
    try { & $Installer -GamePath $Game } finally { $Lock.Dispose() }
    $BackupRoot=Join-Path $Win64 'AHGhostCoopBackups'
    $UpdateBackup=Get-ChildItem -LiteralPath $BackupRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1
    foreach ($Name in $LegacyFiles) {
        Assert (!(Test-Path -LiteralPath (Join-Path $LegacySdk $Name))) "Upgrade left the old mod SDK file $Name"
        Assert (Test-Path -LiteralPath (Join-Path $UpdateBackup.FullName "AHGhostCoop/bridge/runtime/steam/$Name")) "Upgrade did not back up $Name"
    }
    Assert ([IO.File]::ReadAllText($GameSteamDll) -eq 'game SDK') 'Upgrade changed the game SDK'
    $Text=[IO.File]::ReadAllText((Join-Path $Mods 'mods.txt'))
    Assert ($Text.Contains('UnrelatedMod : 1')) 'Unrelated mod changed'
    Assert (($Text -split 'AHGhostCoop : 1').Count -eq 2) 'Duplicate mod enable entry'
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('FeetOffset=-91')) 'User settings changed'
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('MeshYawOffset=0')) 'Old yaw default not migrated'
    [IO.File]::WriteAllText($Config,"[Visual]`nFeetOffset=-91`nMeshYawOffset=15`n")
    & $Installer -GamePath $Game
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('MeshYawOffset=15')) 'Custom yaw correction changed'
    & $Installer -GamePath $Game -CharacterModel story_p3
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=story_p3')) 'Story P3 selection missing'
    & $Installer -GamePath $Game
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=story_p3')) 'Reinstall reset the selected skin'
    & $Installer -GamePath $Game -CharacterModel procedural_p3
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=procedural_p3')) 'Procedural selection missing'
    & $Installer -GamePath $Game
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=procedural_p3')) 'Reinstall reset procedural model'
    & $Installer -GamePath $Game -CharacterModel runner
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=runner')) 'Runner rollback failed'
    & $Installer -GamePath $Game -CharacterModel larisa
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=larisa')) 'Larisa selection missing'
    & $Installer -GamePath $Game
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=larisa')) 'Reinstall reset Larisa'
    & $Installer -GamePath $Game -CharacterModel rafik
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=rafik')) 'Rafik selection missing'
    & $Installer -GamePath $Game
    Assert ((Get-Content -LiteralPath $Config -Raw).Contains('CharacterModel=rafik')) 'Reinstall reset Rafik'
    Assert ((Get-FileHash -LiteralPath $Profile).Hash -eq $ProfileHash) 'Reinstall reset the saved nickname'
    Assert (Test-Path -LiteralPath (Join-Path $Mods 'AHGhostCoopNative\dlls\main.dll')) 'Native DLL missing'
    foreach ($Extension in @('pdb','map')) {
        Assert (!(Test-Path -LiteralPath (Join-Path $Mods "AHGhostCoopNative\dlls\main.$Extension"))) 'Installer copied development symbols'
    }
    # Launchers only hand commands to the already running native service.
    $Start=Join-Path $PackageRoot 'tools/start.ps1'
    $Rejected=$false
    try { & $Start -GamePath $Game -Role Host -Transport LAN -Room room } catch {
        $Rejected=$_.Exception.Message.Contains('Start the game')
    }
    Assert $Rejected 'Launcher accepted a stopped native service'
    $Status=Join-Path $State 'gui_status.tsv'
    [IO.File]::WriteAllText($Status,'test fixture')
    & $Start -GamePath $Game -Role Host -Transport LAN -Room room -Name 'Saved nick'
    $Command=Join-Path $State 'gui_command.tsv'
    $Fields=[IO.File]::ReadAllText($Command).TrimEnd("`r","`n").Split("`t")
    Assert ($Fields.Count -eq 7 -and $Fields[0] -eq 'AHGUI1' -and $Fields[3] -eq 'lan_host' -and
        $Fields[4] -eq 'Saved nick' -and $Fields[5] -eq 'room' -and $Fields[6] -eq '') 'LAN launcher command mismatch'
    & $Start -GamePath $Game -Role Join -Server '192.168.1.10:47777' -Room room
    $Fields=[IO.File]::ReadAllText($Command).TrimEnd("`r","`n").Split("`t")
    Assert ($Fields[3] -eq 'lan_join' -and $Fields[4] -eq '' -and $Fields[5] -eq 'room' -and
        $Fields[6] -eq '192.168.1.10:47777') 'LAN join launcher command mismatch'
    $Before=(Get-FileHash -LiteralPath $Command).Hash
    $Rejected=$false
    try { & $Start -GamePath $Game -Role Join -Transport Steam -Server '192.168.1.10' -Room room } catch { $Rejected=$true }
    Assert ($Rejected -and (Get-FileHash -LiteralPath $Command).Hash -eq $Before) 'Removed Steam transport changed the pending command'
    (Get-Item -LiteralPath $Status).LastWriteTime=(Get-Date).AddSeconds(-10)
    $Rejected=$false
    try { & $Start -GamePath $Game -Role Host -Transport LAN -Room room } catch { $Rejected=$true }
    Assert ($Rejected -and (Get-FileHash -LiteralPath $Command).Hash -eq $Before) 'Stale service accepted a command'
    & $Installer -GamePath $Game -Uninstall
    Assert (!(Test-Path -LiteralPath $NavPak)) 'Navigation pak not removed on uninstall'
    Assert ((Get-Content -LiteralPath (Join-Path $Mods 'mods.txt') -Raw).Contains('AHGhostCoopNative : 0')) 'Uninstall failed'
    foreach ($Name in $RuntimeHashes.Keys) {
        Assert ((Get-FileHash -LiteralPath (Join-Path $Win64 $Name)).Hash -eq $RuntimeHashes[$Name]) "UE4SS dependency changed: $Name"
    }
    [IO.File]::WriteAllBytes((Join-Path $Win64 'UE4SS.dll'),[byte[]]@(1,2,3))
    $UnsupportedHash=(Get-FileHash -LiteralPath (Join-Path $Win64 'UE4SS.dll')).Hash
    $Rejected=$false
    try { & $Installer -GamePath $Game } catch { $Rejected=$_.Exception.Message.Contains('Unsupported UE4SS') }
    Assert $Rejected 'Unknown runtime was accepted'
    Assert ((Get-FileHash -LiteralPath (Join-Path $Win64 'UE4SS.dll')).Hash -eq $UnsupportedHash) 'Unsupported UE4SS was replaced'
    Write-Host 'Installer tests passed: LAN install/update, old SDK cleanup, launchers, service freshness, nickname/skin preservation, UE4SS validation and uninstall.'
} finally {
    $Resolved=[IO.Path]::GetFullPath($Temp)
    $Parent=[IO.Path]::GetFullPath($env:TEMP).TrimEnd('\')+'\'
    if (!$Resolved.StartsWith($Parent,[StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Leaf $Resolved) -notlike 'AHGhostCoop-install-test-*') { throw 'Unsafe fixture cleanup path' }
    Remove-Item -LiteralPath $Resolved -Recurse -Force
}
