param(
    [string]$NoticesDirectory
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

$packageName = 'qmmana-windows-x64'
$packageDirectory = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot 'build\packages'))
$null = [IO.Directory]::CreateDirectory($packageDirectory)

$stagingDirectory = Join-Path $packageDirectory ([guid]::NewGuid().ToString('N'))
$applicationDirectory = Join-Path $stagingDirectory $packageName
$temporaryArchive = Join-Path $stagingDirectory "$packageName.zip"
$publishedArchive = Join-Path $packageDirectory "$packageName.zip"
$backupArchive = Join-Path $stagingDirectory 'previous.zip'
$deployScript = Join-Path $PSScriptRoot 'deploy_gui.bat'
$releaseExecutable = Join-Path $PSScriptRoot 'build\gui-release\bin\qmmana.exe'

$reader = [IO.BinaryReader]::new([IO.File]::OpenRead($releaseExecutable))
try {
    if ($reader.ReadUInt16() -ne 0x5A4D) {
        throw 'The Release executable is not a Windows PE image.'
    }
    $reader.BaseStream.Position = 0x3C
    $reader.BaseStream.Position = $reader.ReadUInt32()
    if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
        throw 'Packaging requires a Windows x64 Release executable.'
    }
}
finally {
    $reader.Dispose()
}

if ($NoticesDirectory) {
    $notices = Get-Item -LiteralPath $NoticesDirectory
    if ($notices -isnot [IO.DirectoryInfo]) {
        throw 'NoticesDirectory must be a filesystem directory.'
    }
}

$null = [IO.Directory]::CreateDirectory($stagingDirectory)
try {
    & $deployScript gui-release $applicationDirectory
    if ($LASTEXITCODE -ne 0) {
        throw "Release deployment failed with exit code $LASTEXITCODE."
    }

    $readme = @(
        'qMMANA for Windows x64'
        ''
        'Extract the entire folder, then open qmmana.exe.'
        'Keep the DLLs and plugin directories beside the application.'
        ''
        'Includes Qt runtime libraries and the Microsoft Visual C++ x64 runtime.'
        'Portions derived from MMANA are copyright 1999-2013 Makoto Mori and Nobuyuki Oba.'
        'The ported MMANA source headers identify LGPL-3.0-or-later.'
    )

    if ($NoticesDirectory) {
        Copy-Item -LiteralPath $notices.FullName -Destination (Join-Path $applicationDirectory 'licenses') -Recurse -Force
        $readme += 'Distribution notices supplied by the packager are in the licenses directory.'
    }
    else {
        $readme += 'Local release candidate. Include the applicable notices and license materials before distribution.'
    }

    Set-Content -LiteralPath (Join-Path $applicationDirectory 'README.txt') -Value $readme -Encoding ASCII
    [IO.Compression.ZipFile]::CreateFromDirectory(
        $applicationDirectory, $temporaryArchive, [IO.Compression.CompressionLevel]::Optimal, $true)

    if ([IO.File]::Exists($publishedArchive)) {
        [IO.File]::Replace($temporaryArchive, $publishedArchive, $backupArchive)
    }
    else {
        [IO.File]::Move($temporaryArchive, $publishedArchive)
    }

    Write-Output $publishedArchive
}
finally {
    if ([IO.File]::Exists($backupArchive) -and -not [IO.File]::Exists($publishedArchive)) {
        [IO.File]::Move($backupArchive, $publishedArchive)
    }
    $resolvedStage = (Resolve-Path -LiteralPath $stagingDirectory).ProviderPath
    $resolvedPackages = (Resolve-Path -LiteralPath $packageDirectory).ProviderPath
    if ([IO.Path]::GetDirectoryName($resolvedStage) -eq $resolvedPackages) {
        Remove-Item -LiteralPath $resolvedStage -Recurse -Force
    }
}
