$ErrorActionPreference='Stop'
$Root=Split-Path -Parent $PSScriptRoot
$Temp=Join-Path $env:TEMP ('AHGhostCoop-package-test-'+[guid]::NewGuid().ToString('N'))
$Fixture=Join-Path $Temp 'source'
$Archive=Join-Path $Temp 'player.zip'
$SymbolsArchive=Join-Path $Temp 'player-symbols.zip'
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Assert($Value,[string]$Message) { if (!$Value) { throw $Message } }
function Assert-Rejected([scriptblock]$Command,[string]$Message) {
    $Rejected=$false
    try { & $Command | Out-Null } catch {
        $Rejected=$_.Exception.Message.Contains($Message)
        if (!$Rejected) { throw }
    }
    Assert $Rejected "Expected rejection: $Message"
}
function Write-FixtureFile([string]$Relative,[string]$Content='fixture') {
    $Path=Join-Path $Fixture $Relative
    New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force | Out-Null
    [IO.File]::WriteAllText($Path,$Content)
}
function Read-ZipText($Zip,[string]$Name) {
    $Entry=$Zip.GetEntry($Name)
    Assert ($null -ne $Entry) "ZIP entry missing: $Name"
    $Reader=New-Object IO.StreamReader($Entry.Open())
    try { $Reader.ReadToEnd() } finally { $Reader.Dispose() }
}
function Assert-DllPdbPath([string]$Path) {
    # Read CodeView debug entries through the PE directory, not arbitrary strings.
    $Bytes=[IO.File]::ReadAllBytes($Path)
    $Pe=[BitConverter]::ToInt32($Bytes,0x3c)
    Assert ([Text.Encoding]::ASCII.GetString($Bytes,$Pe,4) -eq "PE`0`0") 'Not a PE DLL'
    $Optional=$Pe+24
    Assert ([BitConverter]::ToUInt16($Bytes,$Optional) -eq 0x20b) 'Expected an x64 DLL'
    $DebugRva=[BitConverter]::ToUInt32($Bytes,$Optional+112+6*8)
    $DebugSize=[BitConverter]::ToUInt32($Bytes,$Optional+112+6*8+4)
    $Sections=$Optional+[BitConverter]::ToUInt16($Bytes,$Pe+20)
    $DebugOffset=$null
    for ($Index=0; $Index -lt [BitConverter]::ToUInt16($Bytes,$Pe+6); $Index++) {
        $Section=$Sections+40*$Index
        $Rva=[BitConverter]::ToUInt32($Bytes,$Section+12)
        $Size=[Math]::Max([BitConverter]::ToUInt32($Bytes,$Section+8),[BitConverter]::ToUInt32($Bytes,$Section+16))
        if ($DebugRva -ge $Rva -and $DebugRva -lt $Rva+$Size) {
            $DebugOffset=[int]([BitConverter]::ToUInt32($Bytes,$Section+20)+$DebugRva-$Rva)
        }
    }
    Assert ($null -ne $DebugOffset) 'PE debug directory missing'
    $PdbPaths=@(for ($Offset=$DebugOffset; $Offset -lt $DebugOffset+$DebugSize; $Offset+=28) {
        if ([BitConverter]::ToUInt32($Bytes,$Offset+12) -ne 2) { continue }
        $Record=[BitConverter]::ToInt32($Bytes,$Offset+24)
        if ([Text.Encoding]::ASCII.GetString($Bytes,$Record,4) -ne 'RSDS') { continue }
        $Start=$Record+24
        $End=[Array]::IndexOf($Bytes,[byte]0,$Start)
        [Text.Encoding]::UTF8.GetString($Bytes,$Start,$End-$Start)
    })
    Assert ($PdbPaths.Count -eq 1 -and $PdbPaths[0] -ceq 'AHGhostCoopNative.pdb') 'DLL embeds a local or unexpected PDB path'
}
try {
    Assert-DllPdbPath (Join-Path $Root 'dist\AHGhostCoopNative.dll')
    New-Item -ItemType Directory -Path $Fixture -Force | Out-Null
    foreach ($Directory in @('tools','mod','assets')) { Copy-Item -LiteralPath (Join-Path $Root $Directory) -Destination $Fixture -Recurse }
    foreach ($Name in @('README.md','LICENSE','THIRD_PARTY_NOTICES.md','Install.cmd','Host.cmd','Join.cmd','Diagnostics.cmd','DiagnoseStartup.cmd')) {
        Copy-Item -LiteralPath (Join-Path $Root $Name) -Destination $Fixture
    }
    foreach ($Relative in @('native/vendor/minhook-1.3.4/LICENSE.txt','native/vendor/quaternius/LICENSE.txt',
        'native/vendor/quaternius/SOURCE.json','native/vendor/nlohmann-3.12.0/LICENSE.MIT')) {
        $Destination=Join-Path $Fixture $Relative
        New-Item -ItemType Directory -Path (Split-Path -Parent $Destination) -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $Root $Relative) -Destination $Destination
    }
    Write-FixtureFile 'dist/AHGhostCoopNavigation_P.pak' 'PAK layout fixture'
    foreach ($Extension in @('dll','pdb','map')) { Copy-Item -LiteralPath (Join-Path $Root "dist\AHGhostCoopNative.$Extension") -Destination (Join-Path $Fixture 'dist') }
    foreach ($Relative in @('server/private.py','runtime/python/python.exe','runtime/python/python313.dll','runtime/python/python313.zip',
        'mod/AHGhostCoop/state/private.tsv','tools/private.ps1','assets/gameplay/demo.gif')) { Write-FixtureFile $Relative 'Must not ship' }
    $Packager=Join-Path $Fixture 'tools/package.ps1'
    & $Packager -ArchivePath $Archive | Out-Null
    $Zip=[IO.Compression.ZipFile]::OpenRead($Archive)
    try {
        $Entries=@($Zip.Entries | ForEach-Object { $_.FullName.Replace('\','/') })
        foreach ($Name in @('Install.cmd','README.md','tools/install.ps1','tools/start.ps1','dist/AHGhostCoopNative.dll',
            'DiagnoseStartup.cmd','tools/diagnose_startup.ps1',
            'dist/AHGhostCoopNavigation_P.pak','mod/AHGhostCoop/Scripts/main.lua','licenses/nlohmann-json-LICENSE.txt')) {
            Assert ($Entries -contains "AHGhostCoop/$Name") "Missing native release file: $Name"
        }
        Assert (!($Entries -match '(?i)\.(exe|py|pyc|pyd|gif|pdb|map)$|/(server|state|python|__pycache__)/')) 'Python, EXE or development files entered native archive'
        $Readme=Read-ZipText $Zip 'AHGhostCoop/README.md'
        foreach ($Image in [regex]::Matches($Readme,'!\[[^\]]*\]\((assets/[^)]+)\)')) {
            Assert ($Entries -contains ('AHGhostCoop/'+$Image.Groups[1].Value)) 'README references an excluded image'
        }
        $Notices=Read-ZipText $Zip 'AHGhostCoop/THIRD_PARTY_NOTICES.md'
        Assert (!$Notices.Contains('native/vendor/')) 'Broken dependency notice links'
        $Dll=Join-Path $Temp 'packaged.dll'
        [IO.Compression.ZipFileExtensions]::ExtractToFile($Zip.GetEntry('AHGhostCoop/dist/AHGhostCoopNative.dll'),$Dll)
        Assert-DllPdbPath $Dll
    } finally { $Zip.Dispose() }
    $Zip=[IO.Compression.ZipFile]::OpenRead($SymbolsArchive)
    try {
        Assert ($null -ne $Zip.GetEntry('AHGhostCoop-symbols/AHGhostCoopNative.pdb')) 'Separate PDB missing'
        Assert ((Read-ZipText $Zip 'AHGhostCoop-symbols/DLL-SHA256.txt').StartsWith((Get-FileHash $Dll).Hash)) 'Debug symbols do not match DLL'
    } finally { $Zip.Dispose() }
    foreach ($Relative in @('runtime/steam/steam_api64.dll','runtime/steam/ahg_steam_api64.dll','SteamHost.cmd','SteamJoin.cmd')) {
        Write-FixtureFile $Relative 'Old Steam files in a build workspace'
    }
    & $Packager -ArchivePath $Archive | Out-Null
    $Zip=[IO.Compression.ZipFile]::OpenRead($Archive)
    try {
        Assert (!($Zip.Entries.FullName -match '(?i)/runtime/steam/|/Steam(Host|Join)\.cmd$')) 'Old Steam files entered native archive'
    } finally { $Zip.Dispose() }
    $Before=(Get-FileHash $Archive).Hash
    Remove-Item -LiteralPath (Join-Path $Fixture 'dist/AHGhostCoopNavigation_P.pak')
    Assert-Rejected { & $Packager -ArchivePath $Archive } 'Build artifact missing'
    Assert ((Get-FileHash $Archive).Hash -eq $Before) 'Failed package build replaced release'
    Write-Host 'Native release tests passed: LAN package excludes legacy Steam files, Python and game dependencies; licenses and matching symbols included.'
} finally {
    $Resolved=[IO.Path]::GetFullPath($Temp)
    $Parent=[IO.Path]::GetFullPath($env:TEMP).TrimEnd('\')+'\'
    if (!$Resolved.StartsWith($Parent,[StringComparison]::OrdinalIgnoreCase) -or
        (Split-Path -Leaf $Resolved) -notlike 'AHGhostCoop-package-test-*') { throw 'Unsafe fixture cleanup path' }
    if (Test-Path -LiteralPath $Resolved) { Remove-Item -LiteralPath $Resolved -Recurse -Force }
}
