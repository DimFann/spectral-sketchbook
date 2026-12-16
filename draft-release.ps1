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
    $binaryPath = Join-Path $publishDir 'SpectralSketchbook.exe'
    if (-not (Test-Path -LiteralPath $binaryPath -PathType Leaf)) {
        throw "Published executable not found: $binaryPath"
    }
    $installManifest = Join-Path $PSScriptRoot 'build\install_manifest.txt'
    if (-not (Test-Path -LiteralPath $installManifest -PathType Leaf)) {
        throw "Publish manifest not found: $installManifest"
    }
    $publishRoot = [System.IO.Path]::GetFullPath($publishDir) + [System.IO.Path]::DirectorySeparatorChar
    $releaseAssets = @(Get-Content -LiteralPath $installManifest | ForEach-Object {
        $assetPath = [System.IO.Path]::GetFullPath($_)
        if (-not $assetPath.StartsWith($publishRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
            throw "Publish manifest path is outside the publish directory: $assetPath"
        }
        if (-not (Test-Path -LiteralPath $assetPath -PathType Leaf)) {
            throw "Publish asset not found: $assetPath"
        }
        $assetPath
    })
    if ($releaseAssets.Count -eq 0) { throw 'No published release assets were found.' }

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
