[CmdletBinding()]
param([string]$ArchivePath,[string]$SymbolsArchivePath)
$ErrorActionPreference='Stop'
$Root=Split-Path -Parent $PSScriptRoot
$Archive=if ($ArchivePath) { [IO.Path]::GetFullPath($ArchivePath) } else { Join-Path $Root 'dist\AHGhostCoop-0.12.0.zip' }
$SymbolsArchive=if ($SymbolsArchivePath) { [IO.Path]::GetFullPath($SymbolsArchivePath) } else {
    Join-Path (Split-Path -Parent $Archive) ([IO.Path]::GetFileNameWithoutExtension($Archive)+'-symbols.zip')
}
if ($Archive -eq $SymbolsArchive) { throw 'Player and symbols archives must have different paths.' }
foreach ($Name in @('AHGhostCoopNative.dll','AHGhostCoopNative.pdb','AHGhostCoopNative.map','AHGhostCoopNavigation_P.pak')) {
    if (!(Test-Path -LiteralPath (Join-Path $Root "dist\$Name") -PathType Leaf)) { throw "Build artifact missing: dist\$Name" }
}
foreach ($Name in @('steam_api64.dll','SOURCE.json','Steamworks.NET-LICENSE.txt')) {
    if (!(Test-Path -LiteralPath (Join-Path $Root ('runtime/steam/'+$Name)) -PathType Leaf)) {
        throw "Steam dependency missing: $Name. Run tools/setup_steam.ps1 first."
    }
}
$Stage=Join-Path $Root ('local\packages\'+[guid]::NewGuid().ToString('N'))
$Package=Join-Path $Stage 'AHGhostCoop'
New-Item -ItemType Directory -Path $Package -Force | Out-Null
$PlayerFiles=@(
    'README.md','LICENSE','THIRD_PARTY_NOTICES.md','Install.cmd','Host.cmd','Join.cmd','Diagnostics.cmd','SteamHost.cmd','SteamJoin.cmd',
    'assets/sponsor-ru.svg','assets/sponsor-en.svg','assets/ui/steam-lobby.png','assets/ui/teleport-players.png',
    'tools/install.ps1','tools/start.ps1','tools/diagnose.ps1','tools/firewall.ps1',
    'mod/AHGhostCoop/settings.ini','mod/AHGhostCoop/Scripts/main.lua',
    'dist/AHGhostCoopNative.dll','dist/AHGhostCoopNavigation_P.pak',
    'runtime/steam/steam_api64.dll','runtime/steam/SOURCE.json','runtime/steam/Steamworks.NET-LICENSE.txt'
)
foreach ($Relative in $PlayerFiles) {
    $Destination=Join-Path $Package $Relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $Root $Relative) -Destination $Destination
}
# The source README keeps gameplay demonstrations; the player archive needs no GIFs.
$ReadmePath=Join-Path $Package 'README.md'
$Readme=[IO.File]::ReadAllText($ReadmePath)
$Readme=[regex]::Replace($Readme,'(?im)^[ \t]*!\[[^\]\r\n]*\]\(assets/gameplay/[^)\r\n]+\.gif\)[ \t]*\r?\n(?:[ \t]*\r?\n)?','')
[IO.File]::WriteAllText($ReadmePath,$Readme,(New-Object Text.UTF8Encoding($false)))
Copy-Item -LiteralPath (Join-Path $Package 'runtime/steam/steam_api64.dll') -Destination (Join-Path $Package 'runtime/steam/ahg_steam_api64.dll')
$LicenseFiles=@{
    'native/vendor/minhook-1.3.4/LICENSE.txt'='licenses/MinHook-LICENSE.txt'
    'native/vendor/quaternius/LICENSE.txt'='licenses/Quaternius-LICENSE.txt'
    'native/vendor/quaternius/SOURCE.json'='licenses/Quaternius-SOURCE.json'
    'native/vendor/nlohmann-3.12.0/LICENSE.MIT'='licenses/nlohmann-json-LICENSE.txt'
}
New-Item -ItemType Directory -Path (Join-Path $Package 'licenses') -Force | Out-Null
$NoticesPath=Join-Path $Package 'THIRD_PARTY_NOTICES.md'
$Notices=[IO.File]::ReadAllText($NoticesPath)
foreach ($Source in $LicenseFiles.Keys) {
    Copy-Item -LiteralPath (Join-Path $Root $Source) -Destination (Join-Path $Package $LicenseFiles[$Source])
    $Notices=$Notices.Replace($Source,$LicenseFiles[$Source])
}
[IO.File]::WriteAllText($NoticesPath,$Notices,(New-Object Text.UTF8Encoding($false)))
# A release cannot accidentally carry an old interpreter, Python bridge or UE4SS.
foreach ($File in Get-ChildItem -LiteralPath $Package -Recurse -Force) {
    if ($File.Name -in @('UE4SS.dll','dwmapi.dll','UE4SS-settings.ini','MemberVariableLayout.ini','UE4SS_Signatures') -or
        $File.Extension -in @('.exe','.py','.pyc','.pyd','.gif','.pdb','.map') -or
        $File.FullName -match '[\\/](server|state|__pycache__|python)[\\/]') { throw "Excluded release input: $($File.Name)" }
}
$Symbols=Join-Path $Stage 'AHGhostCoop-symbols'
New-Item -ItemType Directory -Path $Symbols -Force | Out-Null
foreach ($Extension in @('pdb','map')) { Copy-Item -LiteralPath (Join-Path $Root "dist\AHGhostCoopNative.$Extension") -Destination $Symbols }
$DllHash=(Get-FileHash -LiteralPath (Join-Path $Package 'dist\AHGhostCoopNative.dll') -Algorithm SHA256).Hash
[IO.File]::WriteAllText((Join-Path $Symbols 'DLL-SHA256.txt'),"$DllHash  AHGhostCoopNative.dll`r`n")
[IO.File]::WriteAllText((Join-Path $Symbols 'README.txt'),"Optional matching debug symbols. PDB files can contain build-machine source paths; no symbols are required to install the mod.`r`n")
Add-Type -AssemblyName System.IO.Compression.FileSystem,System.IO.Compression
function Write-PackageArchive([string]$Directory,[string]$Destination) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force | Out-Null
    $TemporaryArchive=$Destination+'.'+[guid]::NewGuid().ToString('N')+'.tmp'
    try {
        $Zip=[IO.Compression.ZipFile]::Open($TemporaryArchive,[IO.Compression.ZipArchiveMode]::Create)
        try {
            $Prefix=Split-Path -Leaf $Directory
            foreach ($File in Get-ChildItem -LiteralPath $Directory -File -Recurse -Force) {
                $Relative=$File.FullName.Substring($Directory.Length+1).Replace('\','/')
                [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($Zip,$File.FullName,"$Prefix/$Relative",[IO.Compression.CompressionLevel]::Optimal)
            }
        } finally { $Zip.Dispose() }
        Move-Item -LiteralPath $TemporaryArchive -Destination $Destination -Force
    } finally { if (Test-Path -LiteralPath $TemporaryArchive -PathType Leaf) { Remove-Item -LiteralPath $TemporaryArchive -Force } }
}
Write-PackageArchive $Symbols $SymbolsArchive
Write-PackageArchive $Package $Archive
Write-Host "Player package: $Archive"
Write-Host "Optional debugging symbols: $SymbolsArchive"
Write-Host "Staging copy: $Package"
Get-FileHash -LiteralPath $Archive,$SymbolsArchive -Algorithm SHA256
