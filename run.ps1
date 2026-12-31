#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$QtBin,
    [string]$BuildDir,
    [switch]$Test,
    [switch]$BuildOnly,
    [switch]$DeviceTests,
    [string]$FFmpegBin
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'windows\toolchain.ps1')
if (!$BuildDir) { $BuildDir = Join-Path $PSScriptRoot 'build-windows' }
$QtBin = Resolve-QtBin $QtBin
$testing = if ($Test -or $DeviceTests) { 'ON' } else { 'OFF' }
$devices = if ($DeviceTests) { 'ON' } else { 'OFF' }
$oldPath = $env:Path
$oldLogging = $env:QT_FORCE_STDERR_LOGGING
try {
    if (!$BuildOnly -or $testing -eq 'ON') {
        $FFmpegBin = Resolve-FFmpegBin $FFmpegBin
        $env:Path = "$FFmpegBin;$QtBin;$oldPath"
    } else {
        $env:Path = "$QtBin;$oldPath"
    }
    foreach ($tool in 'cmake.exe', 'ninja.exe', 'g++.exe') {
        if (!(Test-Path -LiteralPath "$QtBin\$tool" -PathType Leaf)) {
            throw "Missing $tool in $QtBin. See README.md."
        }
    }
    $options = @('-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', '-DQT_VERSION_MAJOR=6',
                 "-DBUILD_TESTING=$testing")
    if ($testing -eq 'ON') { $options += "-DKIEY_ENABLE_DEVICE_TESTS=$devices" }
    & "$QtBin\cmake.exe" -S $PSScriptRoot -B $BuildDir @options
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    & "$QtBin\cmake.exe" --build $BuildDir --parallel 4
    if ($LASTEXITCODE) { throw 'Build failed' }
    if ($testing -eq 'ON') {
        $env:QT_FORCE_STDERR_LOGGING = '1'
        if ($DeviceTests) {
            Write-Warning 'Device tests capture the desktop, system audio and microphone and play test tones.'
        }
        & "$QtBin\ctest.exe" --test-dir $BuildDir --output-on-failure
        if ($LASTEXITCODE) { throw 'CTest failed' }
    }
    if (!$BuildOnly) {
        Start-Process -FilePath (Join-Path $BuildDir 'kiey-rc.exe') -WorkingDirectory $BuildDir
    }
} finally {
    $env:Path = $oldPath
    $env:QT_FORCE_STDERR_LOGGING = $oldLogging
}
