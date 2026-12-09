[CmdletBinding()]
param(
    [string] $Toolchain,
    [string] $OutputDirectory = (Join-Path $PSScriptRoot 'bin'),
    [switch] $Tests
)
$ErrorActionPreference = 'Stop'

function Resolve-Compiler([string[]] $Names) {
    foreach ($name in $Names) {
        if ($Toolchain) {
            $candidate = Join-Path $Toolchain "$name.exe"
            if (Test-Path -LiteralPath $candidate) { return $candidate }
        }
        $command = Get-Command $name -ErrorAction SilentlyContinue
        if ($command) { return $command.Source }
    }
    throw 'MinGW-w64 or LLVM-MinGW was not found. Add its bin folder to PATH or pass -Toolchain <bin folder>. The prebuilt EXE and DLL do not need rebuilding.'
}

function Invoke-Compiler([string] $Program, [string[]] $Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with code $LASTEXITCODE" }
}

$cc = Resolve-Compiler @('x86_64-w64-mingw32-gcc', 'gcc')
$cxx = Resolve-Compiler @('x86_64-w64-mingw32-g++', 'g++')
$target = & $cxx -dumpmachine
if ($LASTEXITCODE -ne 0 -or $target -notmatch 'x86_64.*(mingw|windows)') {
    throw "Expected a Windows x86_64 compiler, got: $target"
}
$OutputDirectory = [IO.Path]::GetFullPath($OutputDirectory)
$objects = Join-Path $OutputDirectory 'objects'
New-Item -ItemType Directory -Path $objects -Force | Out-Null
$src = Join-Path $PSScriptRoot 'src'
$minhook = Join-Path $PSScriptRoot 'third_party\minhook'
$includes = @("-I$src", "-I$(Join-Path $minhook 'include')", "-I$(Join-Path $minhook 'src')", "-I$(Join-Path $minhook 'src\hde')")
$objectFiles = @()
foreach ($name in @('buffer', 'hook', 'trampoline', 'hde\hde64')) {
    $source = Join-Path $minhook "src\$name.c"
    $object = Join-Path $objects (($name -replace '\\', '-') + '.o')
    Invoke-Compiler $cc (@('-c', '-O2', '-std=c11', '-D_WIN32_WINNT=0x0A00') + $includes + @($source, '-o', $object))
    $objectFiles += $object
}
$dllSources = @('main.cpp', 'tracking.cpp', 'tracking_input.cpp', 'freetrack_input.cpp', 'camera_hook.cpp', 'camera_profile.cpp', 'native_menu.cpp', 'native_ui_profile.cpp', 'hotkeys.cpp', 'app_settings.cpp', 'async_input.cpp', 'async_log.cpp') | ForEach-Object { Join-Path $src $_ }
$common = @('-O2', '-std=c++20', '-static', '-D_WIN32_WINNT=0x0A00', '-Wall', '-Wextra')
Invoke-Compiler $cxx ($common + @('-shared') + $includes + $dllSources + $objectFiles + @('-lws2_32', '-lbcrypt', '-luser32', '-ldinput8', '-ldxguid', '-o', (Join-Path $OutputDirectory 'DirtTownTobii.dll')))
Invoke-Compiler $cxx ($common + @('-municode', (Join-Path $src 'launcher.cpp'), '-lshell32', '-ladvapi32', '-luser32', '-lcomdlg32', '-o', (Join-Path $OutputDirectory 'DirtTownTobii.exe')))
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'DirtTownTobii.ini') -Destination $OutputDirectory -Force
if ($Tests) {
    $buildTest = Join-Path $OutputDirectory 'steam-build-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\steam_build_tests.cpp'), '-o', $buildTest))
    & $buildTest
    if ($LASTEXITCODE -ne 0) { throw 'Steam build detection tests failed.' }
    $sessionTest = Join-Path $OutputDirectory 'launcher-session-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\launcher_session_tests.cpp'), '-o', $sessionTest))
    & $sessionTest
    if ($LASTEXITCODE -ne 0) { throw 'Launcher session tests failed.' }
    $launcherTest = Join-Path $OutputDirectory 'launcher-options-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\launcher_options_tests.cpp'), '-lshell32', '-o', $launcherTest))
    & $launcherTest
    if ($LASTEXITCODE -ne 0) { throw 'Launcher argument tests failed.' }
    foreach ($suite in @('freetrack', 'tracking_input')) {
        $test = Join-Path $OutputDirectory "$suite-tests.exe"
        $testSources = @((Join-Path $PSScriptRoot "tests\${suite}_tests.cpp"), (Join-Path $src 'tracking.cpp'), (Join-Path $src 'freetrack_input.cpp'), (Join-Path $src 'tracking_input.cpp'))
        Invoke-Compiler $cxx ($common + $includes + $testSources + @('-lws2_32', '-o', $test))
        & $test
        if ($LASTEXITCODE -ne 0) { throw "$suite tests failed." }
    }
    $test = Join-Path $OutputDirectory 'tracking-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\tracking_tests.cpp'), (Join-Path $src 'tracking.cpp'), '-lws2_32', '-o', $test))
    & $test
    if ($LASTEXITCODE -ne 0) { throw 'Tracking tests failed.' }
    $test = Join-Path $OutputDirectory 'integration-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\integration_tests.cpp'), (Join-Path $src 'tracking.cpp'), '-lws2_32', '-o', $test))
    & $test
    if ($LASTEXITCODE -ne 0) { throw 'UDP-to-camera integration tests failed.' }
    $cameraTest = Join-Path $PSScriptRoot 'tests\camera_tests.cpp'
    if (Test-Path -LiteralPath $cameraTest) {
        $test = Join-Path $OutputDirectory 'camera-tests.exe'
        Invoke-Compiler $cxx ($common + $includes + @($cameraTest, (Join-Path $src 'camera_profile.cpp'), '-o', $test))
        & $test
        if ($LASTEXITCODE -ne 0) { throw 'Camera tests failed.' }
    }
    $test = Join-Path $OutputDirectory 'native-ui-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\native_ui_tests.cpp'), (Join-Path $src 'native_ui_profile.cpp'), '-o', $test))
    & $test
    if ($LASTEXITCODE -ne 0) { throw 'Native UI profile tests failed.' }
    foreach ($suite in @('hotkeys', 'settings', 'async_input')) {
        $test = Join-Path $OutputDirectory "$suite-tests.exe"
        $testSources = @((Join-Path $PSScriptRoot "tests\${suite}_tests.cpp"), (Join-Path $src 'hotkeys.cpp'))
        if ($suite -eq 'settings') { $testSources += (Join-Path $src 'app_settings.cpp') }
        if ($suite -eq 'async_input') { $testSources += (Join-Path $src 'async_input.cpp') }
        Invoke-Compiler $cxx ($common + $includes + $testSources + @('-ldinput8', '-ldxguid', '-luser32', '-o', $test))
        & $test
        if ($LASTEXITCODE -ne 0) { throw "$suite tests failed." }
    }
    $test = Join-Path $OutputDirectory 'tracking-clock-tests.exe'
    Invoke-Compiler $cxx ($common + $includes + @((Join-Path $PSScriptRoot 'tests\tracking_clock_tests.cpp'), '-o', $test))
    & $test
    if ($LASTEXITCODE -ne 0) { throw 'Tracking clock tests failed.' }
}
Write-Host "Built DirtTownTobii.exe and DirtTownTobii.dll in $OutputDirectory"
