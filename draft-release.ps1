param(
    [switch]$Major,
    [switch]$Minor
)

$ErrorActionPreference = 'Stop'
if ($Major -eq $Minor) {
    throw 'Specify exactly one version increment: -Major or -Minor.'
}

$gitCommand = Get-Command git -ErrorAction SilentlyContinue
if (-not $gitCommand) { throw 'Git is required.' }
$ghCommand = Get-Command gh -ErrorAction SilentlyContinue
if (-not $ghCommand) { throw 'GitHub CLI (gh) is required.' }

function New-ReleaseArchive {
    param([string]$ArchivePath, [string[]]$Files)

    if (Test-Path -LiteralPath $ArchivePath -PathType Leaf) {
        Remove-Item -LiteralPath $ArchivePath -Force
    }
    $archive = [System.IO.Compression.ZipFile]::Open($ArchivePath, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($file in $Files) {
            [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, $file, [System.IO.Path]::GetFileName($file), [System.IO.Compression.CompressionLevel]::Optimal
            ) | Out-Null
        }
    }
    finally {
        $archive.Dispose()
    }

    $archive = [System.IO.Compression.ZipFile]::OpenRead($ArchivePath)
    try {
        $entries = @($archive.Entries | ForEach-Object { $_.FullName })
        if ($entries.Count -ne $Files.Count) { throw 'Release archive contents do not match the publish files.' }
        foreach ($file in $Files) {
            if ($entries -notcontains [System.IO.Path]::GetFileName($file)) {
                throw "Release archive is missing $file"
            }
        }
    }
    finally {
        $archive.Dispose()
    }
    return $ArchivePath
}

$versionPath = Join-Path $PSScriptRoot 'VERSION'
if (-not (Test-Path -LiteralPath $versionPath -PathType Leaf)) {
    throw "Version file not found: $versionPath"
}

Push-Location $PSScriptRoot
try {
    $branch = & $gitCommand.Source branch --show-current
    if ($LASTEXITCODE -ne 0 -or -not $branch) {
        throw 'Run this script from a checked-out Git branch.'
    }

    & $ghCommand.Source auth status *> $null
    if ($LASTEXITCODE -ne 0) { throw 'Authenticate with GitHub CLI first: gh auth login' }

    $defaultBranch = & $ghCommand.Source repo view --json defaultBranchRef --jq '.defaultBranchRef.name'
    if ($LASTEXITCODE -ne 0) { throw 'Unable to read the GitHub repository default branch.' }
    if ($branch.Trim() -ne $defaultBranch.Trim()) {
        throw "Switch to the default branch '$($defaultBranch.Trim())' before drafting a release."
    }

    $status = & $gitCommand.Source status --porcelain
    if ($LASTEXITCODE -ne 0) { throw 'Unable to inspect the Git working tree.' }
    if ($status) { throw 'The Git working tree must be clean before drafting a release.' }

    & $gitCommand.Source fetch origin
    if ($LASTEXITCODE -ne 0) { throw 'Unable to fetch from origin.' }

    $localCommit = (& $gitCommand.Source rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'Unable to read the current commit.' }
    $remoteBranch = & $gitCommand.Source ls-remote origin "refs/heads/$($branch.Trim())"
    if ($LASTEXITCODE -ne 0) { throw 'Unable to read the default branch from origin.' }
    if (-not $remoteBranch) { throw "The default branch '$($branch.Trim())' was not found on origin." }
    $remoteCommit = ($remoteBranch -split '\s+')[0]
    if ($localCommit -ne $remoteCommit) {
        throw 'The local default branch must match origin before drafting a release. Pull or push changes, then retry.'
    }

    $currentVersion = (Get-Content -LiteralPath $versionPath -Raw).Trim()
    if ($currentVersion -notmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$') {
        throw "Invalid VERSION '$currentVersion'. Expected MAJOR.MINOR, for example 0.1."
    }
    $versionParts = $currentVersion -split '\.'
    $majorVersion = [int64]::Parse($versionParts[0])
    $minorVersion = [int64]::Parse($versionParts[1])
    if ($Major) {
        $majorVersion++
        $minorVersion = 0
    }
    else {
        $minorVersion++
    }
    $newVersion = "$majorVersion.$minorVersion"
    $releaseTag = "v$newVersion"

    $localTag = & $gitCommand.Source tag --list $releaseTag
    if ($LASTEXITCODE -ne 0) { throw 'Unable to inspect local Git tags.' }
    if ($localTag) { throw "Tag '$releaseTag' already exists locally." }
    $remoteTag = & $gitCommand.Source ls-remote --tags origin "refs/tags/$releaseTag" "refs/tags/$releaseTag^{}"
    if ($LASTEXITCODE -ne 0) { throw 'Unable to inspect GitHub tags.' }
    if ($remoteTag) { throw "Tag '$releaseTag' already exists on origin." }

    & (Join-Path $PSScriptRoot 'build.ps1') -Publish
    $publishDir = Join-Path $PSScriptRoot 'publish'
    $windowsPublishDir = Join-Path $publishDir 'windows-x64'
    $linuxPublishDir = Join-Path $publishDir 'linux-x64'
    $windowsExecutable = Join-Path $windowsPublishDir 'SpectralSketchbook.exe'
    $linuxExecutable = Join-Path $linuxPublishDir 'SpectralSketchbook'
    foreach ($executable in @($windowsExecutable, $linuxExecutable)) {
        if (-not (Test-Path -LiteralPath $executable -PathType Leaf)) {
            throw "Published executable not found: $executable"
        }
    }
    $installManifest = Join-Path $PSScriptRoot 'build\install_manifest.txt'
    if (-not (Test-Path -LiteralPath $installManifest -PathType Leaf)) {
        throw "Publish manifest not found: $installManifest"
    }
    $windowsPublishRoot = [System.IO.Path]::GetFullPath($windowsPublishDir) + [System.IO.Path]::DirectorySeparatorChar
    $windowsFiles = @(Get-Content -LiteralPath $installManifest | ForEach-Object {
        $assetPath = [System.IO.Path]::GetFullPath($_)
        if (-not $assetPath.StartsWith($windowsPublishRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "Windows publish manifest path is outside its directory: $assetPath"
        }
        if (-not (Test-Path -LiteralPath $assetPath -PathType Leaf)) {
            throw "Windows publish asset not found: $assetPath"
        }
        $assetPath
    })
    $linuxFiles = @(Get-ChildItem -LiteralPath $linuxPublishDir -File | Sort-Object Name | ForEach-Object { $_.FullName })
    foreach ($requiredName in @('LICENSE.txt', 'SDL3-LICENSE.txt', 'DearImGui-LICENSE.txt')) {
        if (-not (Test-Path -LiteralPath (Join-Path $windowsPublishDir $requiredName) -PathType Leaf)) {
            throw "Windows publish package is missing $requiredName"
        }
        if (-not (Test-Path -LiteralPath (Join-Path $linuxPublishDir $requiredName) -PathType Leaf)) {
            throw "Linux publish package is missing $requiredName"
        }
    }
    if ($windowsFiles.Count -eq 0 -or $linuxFiles.Count -eq 0) { throw 'One or more platform publish packages are empty.' }

    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $releaseAssets = @(
        (New-ReleaseArchive (Join-Path $publishDir "SpectralSketchbook-$releaseTag-win-x64.zip") $windowsFiles)
        (New-ReleaseArchive (Join-Path $publishDir "SpectralSketchbook-$releaseTag-linux-x64.zip") $linuxFiles)
    )

    [System.IO.File]::WriteAllText($versionPath, "$newVersion`n", [System.Text.Encoding]::ASCII)
    & $gitCommand.Source add -- VERSION
    if ($LASTEXITCODE -ne 0) { throw 'Unable to stage VERSION.' }
    & $gitCommand.Source commit -m "Release $releaseTag"
    if ($LASTEXITCODE -ne 0) { throw 'Unable to commit the version update.' }
    $releaseCommit = (& $gitCommand.Source rev-parse HEAD).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'Unable to read the version commit.' }
    & $gitCommand.Source push origin HEAD
    if ($LASTEXITCODE -ne 0) { throw "Version commit created locally but could not be pushed. Push it, then create the draft with: gh release create $releaseTag --draft --generate-notes --target $releaseCommit" }

    & $ghCommand.Source release create $releaseTag --draft --title "Spectral Sketchbook $releaseTag" --generate-notes --target $releaseCommit @releaseAssets
    if ($LASTEXITCODE -ne 0) {
        throw "Version commit was pushed, but draft release creation failed. Retry with: gh release create $releaseTag --draft --title 'Spectral Sketchbook $releaseTag' --generate-notes --target $releaseCommit"
    }
    Write-Host "Drafted GitHub release $releaseTag"
}
finally {
    Pop-Location
}
