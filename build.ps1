param([switch]$Run, [string]$Config = 'Release')
$ErrorActionPreference = 'Stop'
$cmakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
if ($cmakeCommand) { $cmakeExe = $cmakeCommand.Source }
else {
    $pythonCommand = Get-Command python -ErrorAction SilentlyContinue
    if (-not $pythonCommand) { throw 'Install CMake 3.24+ and Visual Studio with Desktop development with C++.' }
    $cmakeExe = & $pythonCommand.Source -c "import cmake; print(cmake.CMAKE_BIN_DIR + '/cmake.exe')"
    if ($LASTEXITCODE -ne 0) { throw 'Install CMake: python -m pip install cmake' }
}
& $cmakeExe -S $PSScriptRoot -B "$PSScriptRoot/build"
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
& $cmakeExe --build "$PSScriptRoot/build" --config $Config --parallel
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
& $cmakeExe --build "$PSScriptRoot/build" --config $Config --target RUN_TESTS
if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
if ($Run) {
    Push-Location $PSScriptRoot
    try { & "$PSScriptRoot/build/$Config/SpectralSketchbook.exe" } finally { Pop-Location }
}
