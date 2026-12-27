# Create a self-contained Windows playtest from the game's runtime inputs.
[CmdletBinding()]
param(
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9.-]{0,48}$')]
    [string]$Version = 'playtest',
    [string]$EngineRoot = $env:UE_59_ROOT,
    [string]$OutputRoot = (Join-Path $env:LOCALAPPDATA 'ALIVE\Builds')
)

$ErrorActionPreference = 'Stop'
if (!$EngineRoot) { $EngineRoot = 'C:\Program Files\Epic Games\UE_5.9' }
$uat = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
if (!(Test-Path -LiteralPath $uat)) { throw 'Set UE_59_ROOT to the installed UE 5.9 directory.' }

$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $OutputRoot ($Version + '-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
$source = Join-Path $build 'Project'
$archive = Join-Path $build 'Archive'
$project = Join-Path $source 'src_game\ALIVEGame.uproject'
$compiled = Join-Path $archive 'Windows'
$asset = 'src_game\Content\ALIVE\Props\Scalpel\SM_Scalpel.uasset'
if ((Get-Item -LiteralPath (Join-Path $repo $asset)).Length -lt 4096) {
    throw 'Scalpel asset is missing. Run git lfs pull before packaging.'
}
if (Test-Path -LiteralPath $build) { throw "Use a fresh output path. Already exists at $build" }
New-Item -ItemType Directory -Path $source | Out-Null

# Do not copy local settings, Saved, firmware or unrelated level content.
$files = @('src_game\ALIVEGame.uproject', 'src_game\Config\DefaultGame.ini',
    'src_game\Config\DefaultGameUserSettings.ini','src_game\Config\DefaultInput.ini',
    'src_game\Config\DefaultEngine.ini', $asset)
$files += Get-ChildItem -LiteralPath (Join-Path $repo 'src_game\Source') -Recurse -File |
    Where-Object { $_.Extension -in '.h','.cpp','.cs','.inl' } |
    ForEach-Object { $_.FullName.Substring($repo.Length+1) }
foreach ($relative in $files) {
    $dest = Join-Path $source $relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $dest) | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo $relative) -Destination $dest
}
Write-Output "Building in $build"
& $uat BuildCookRun "-project=$project" -platform=Win64 -clientconfig=Shipping -build -cook -stage -pak -iostore -compressed -archive "-archivedirectory=$archive" '-map=/Engine/Maps/Entry' -prereqs -nodebuginfo -nop4 -unattended -utf8output |
    Tee-Object -FilePath (Join-Path $build 'Packaging.log')
if ($LASTEXITCODE -ne 0) { throw "Unreal packaging failed. See $build\Packaging.log" }

# Fail if a plug-in has silently edited the project while cooking.
foreach ($relative in $files) {
    $original = (Get-FileHash -LiteralPath (Join-Path $repo $relative) -Algorithm SHA256).Hash
    $staged = (Get-FileHash -LiteralPath (Join-Path $source $relative) -Algorithm SHA256).Hash
    if ($original -ne $staged) { throw "Input changed during packaging: $relative" }
}

$launcher = Join-Path $compiled 'ALIVEGame.exe'
if (!(Test-Path -LiteralPath $launcher -PathType Leaf)) { throw "No game launcher at $launcher" }

# Zen may keep cooked files outside Saved\Cooked. Check the actual IoStore index.
$paks = Join-Path $compiled 'ALIVEGame\Content\Paks'
$scalpelFound = $false
foreach ($toc in Get-ChildItem -LiteralPath $paks -Filter '*.utoc' -File) {
    if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($toc.FullName)) -match 'SM_Scalpel\.uasset') {
        $scalpelFound = $true
        break
    }
}
if (!$scalpelFound) { throw 'Missing Precision Surgeon mesh in the staged game.' }

# Omit UAT manifests and build logs. Archive only the game and its dependencies.
$runtime = @(Get-Item -LiteralPath $launcher)
$notice = Join-Path $compiled 'NOTICES.txt'
if (Test-Path -LiteralPath $notice) { $runtime += Get-Item -LiteralPath $notice }
foreach ($folder in 'ALIVEGame', 'Engine') {
    $runtime += Get-ChildItem -LiteralPath (Join-Path $compiled $folder) -Recurse -File
}
$marker = Join-Path $compiled 'Engine\Config\StagedBuild_ALIVEGame.ini'
$unexpected = $runtime | Where-Object {
    # UE emits an empty UTF-8 marker. No other loose configuration belongs here.
    ($_.Extension -in '.pdb','.obj','.cpp','.h','.log','.uproject','.pem','.key','.ini','.ino') -and
        !($_.FullName -eq $marker -and $_.Length -le 3 -and ![IO.File]::ReadAllText($marker))
}
if ($unexpected) { throw ("Check unexpected staged files: " + ($unexpected.FullName -join ', ')) }

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$licenses = Join-Path $EngineRoot 'Engine\Source\ThirdParty\Licenses'
$notices = Join-Path $build 'ThirdPartyNotices.zip'
$optimal = [IO.Compression.CompressionLevel]::Optimal
[IO.Compression.ZipFile]::CreateFromDirectory($licenses, $notices, $optimal, $false)
$zip = Join-Path $build "ALIVE-$Version-Windows-x64.zip"
$bundle = [IO.Compression.ZipFile]::Open($zip, [IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($file in $runtime) {
        $relative = $file.FullName.Substring($compiled.Length+1).Replace('\','/')
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($bundle, $file.FullName, $relative, $optimal) | Out-Null
    }
    $guide = Join-Path $repo 'docs\PLAYTEST.txt'
    $credits = Join-Path $repo 'docs\THIRD_PARTY_ASSETS.md'
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($bundle, $guide, 'START HERE.txt') | Out-Null
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($bundle, $credits, 'ALIVEGame/Credits/Third-party assets.txt') | Out-Null
    [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($bundle, $notices, 'ALIVEGame/Credits/ThirdPartyNotices.zip') | Out-Null
} finally {
    $bundle.Dispose()
}
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash.ToLowerInvariant()
"$hash  $(Split-Path -Leaf $zip)" | Set-Content -LiteralPath "$zip.sha256" -Encoding Ascii
Write-Output "Playtest ready at $zip"
Write-Output "SHA256 $hash"
