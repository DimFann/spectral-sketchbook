param([switch]$Run, [switch]$Publish, [string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
if (@('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel') -notcontains $Config) {
    throw "Unsupported build configuration '$Config'."
}
$wslCommand = $null
if ($Publish) {
    $wslCommand = Get-Command wsl.exe -ErrorAction SilentlyContinue
    if (-not $wslCommand) { throw 'WSL is required for -Publish to build the Linux x64 distributable.' }
}
$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmakeCommand) { $cmakeExe = $cmakeCommand.Source }
else {
    $pythonCommand = Get-Command python -ErrorAction SilentlyContinue
    if (-not $pythonCommand) { throw 'Install CMake 3.24+ and Visual Studio with Desktop development with C++.' }
    $cmakeExe = & $pythonCommand.Source -c "import cmake; print(cmake.CMAKE_BIN_DIR + '/cmake.exe')"
    if ($LASTEXITCODE -ne 0) { throw 'Install CMake: python -m pip install cmake' }
}
$buildDir = Join-Path $PSScriptRoot 'build'
$cachePath = Join-Path $buildDir 'CMakeCache.txt'
if (Test-Path -LiteralPath $cachePath) {
    $cache = Get-Content -LiteralPath $cachePath
    $expectedPaths = @{
        CMAKE_HOME_DIRECTORY = $PSScriptRoot
        CMAKE_CACHEFILE_DIR = $buildDir
    }
    foreach ($key in $expectedPaths.Keys) {
        $entry = $cache | Where-Object { $_ -like "${key}:INTERNAL=*" } | Select-Object -First 1
        if (-not $entry) { continue }
        $cachedPath = [System.IO.Path]::GetFullPath(($entry -split '=', 2)[1]).TrimEnd('\', '/')
        $expectedPath = [System.IO.Path]::GetFullPath($expectedPaths[$key]).TrimEnd('\', '/')
        if ($cachedPath -ne $expectedPath) {
            $backupDir = Join-Path $PSScriptRoot ("build.backup-" + [guid]::NewGuid().ToString('N'))
            # Only move the build directory and keep its backup inside this repository.
            foreach ($path in @($buildDir, $backupDir)) {
                if ([System.IO.Path]::GetDirectoryName([System.IO.Path]::GetFullPath($path)) -ne $PSScriptRoot) {
                    throw "Build directory is outside the repository: $path"
                }
            }
            Write-Host "Build cache refers to a different location. Preserving old build in $backupDir"
            Move-Item -LiteralPath $buildDir -Destination $backupDir
            break
        }
    }
}
& $cmakeExe -S $PSScriptRoot -B "$PSScriptRoot/build"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
$platformEntry = Get-Content -LiteralPath $cachePath | Where-Object { $_ -like 'CMAKE_GENERATOR_PLATFORM:INTERNAL=*' } | Select-Object -First 1
$generatorPlatform = if ($platformEntry) { ($platformEntry -split '=', 2)[1] } else { '' }
if ($generatorPlatform -and $generatorPlatform -ne 'x64') {
    throw 'The Windows build must target x64.'
}
& $cmakeExe --build "$PSScriptRoot/build" --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
& $cmakeExe --build "$PSScriptRoot/build" --config $Config --target RUN_TESTS
if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
if ($Publish) {
    $publishDir = Join-Path $PSScriptRoot 'publish'
    New-Item -ItemType Directory -Path $publishDir -Force | Out-Null
    $installManifest = Join-Path $buildDir 'install_manifest.txt'
    if (Test-Path -LiteralPath $installManifest -PathType Leaf) {
        $publishRoot = [System.IO.Path]::GetFullPath($publishDir) + [System.IO.Path]::DirectorySeparatorChar
        foreach ($installedFile in Get-Content -LiteralPath $installManifest) {
            $installedPath = [System.IO.Path]::GetFullPath($installedFile)
            if (-not $installedPath.StartsWith($publishRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
                throw "Install manifest path is outside the publish directory: $installedPath"
            }
            if (Test-Path -LiteralPath $installedPath -PathType Leaf) {
                Remove-Item -LiteralPath $installedPath -Force
            }
        }
    }
    $windowsPublishDir = Join-Path $publishDir 'windows-x64'
    New-Item -ItemType Directory -Path $windowsPublishDir -Force | Out-Null
    & $cmakeExe --install $buildDir --config $Config --prefix $windowsPublishDir
    if ($LASTEXITCODE -ne 0) { throw 'Publishing failed.' }

    $linuxRepoPath = & $wslCommand.Source --exec wslpath -a $PSScriptRoot
    if ($LASTEXITCODE -ne 0 -or -not $linuxRepoPath) { throw 'Could not map the repository path into WSL.' }
    $linuxRepoPath = ($linuxRepoPath | Out-String).Trim()
    $linuxArchitecture = & $wslCommand.Source --exec uname -m
    if ($LASTEXITCODE -ne 0 -or $linuxArchitecture.Trim() -ne 'x86_64') {
        throw 'The default WSL distribution must be x86_64 to publish the Linux x64 build.'
    }
    New-Item -ItemType Directory -Path (Join-Path $publishDir 'linux-x64') -Force | Out-Null
    $quotedLinuxRepoPath = "'" + $linuxRepoPath.Replace("'", "'\''") + "'"
    $linuxBuildCommand = "set -e; cd $quotedLinuxRepoPath; cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=$Config; cmake --build build-linux --parallel; ctest --test-dir build-linux --output-on-failure; cmake --install build-linux --prefix publish/linux-x64"
    & $wslCommand.Source --exec bash -lc $linuxBuildCommand
    if ($LASTEXITCODE -ne 0) { throw 'WSL Linux x64 build, tests, or publishing failed.' }
    Write-Host "Published Windows x64 and Linux x64 distributables to $publishDir"
}
if ($Run) {
    Push-Location $PSScriptRoot
    try { & "$PSScriptRoot/build/$Config/SpectralSketchbook.exe" } finally { Pop-Location }
}
