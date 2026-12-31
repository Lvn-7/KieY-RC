#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$QtBin,
    [string]$BuildDir,
    [string]$Destination,
    [string]$FFmpegBin
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (!$BuildDir) { $BuildDir = Join-Path $root 'build-windows' }
if (!$Destination) { $Destination = Join-Path $root 'dist' }
. (Join-Path $PSScriptRoot 'toolchain.ps1')
$QtBin = Resolve-QtBin $QtBin
$ffbin = Resolve-FFmpegBin $FFmpegBin
$ffroot = Split-Path $ffbin
$prefix = Split-Path $QtBin
$plugins = Join-Path $prefix 'share\qt6\plugins'
$pacman = Join-Path (Split-Path $prefix) 'usr\bin\pacman.exe'
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
foreach ($file in $tar, $pacman, "$QtBin\objdump.exe", "$ffroot\LICENSE", "$ffroot\README.txt") {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Missing $file. Packaging requires MSYS2 UCRT64 and the Gyan shared build. See README.md."
    }
}
& (Join-Path $root 'run.ps1') -QtBin $QtBin -FFmpegBin $ffbin -BuildDir $BuildDir -Test -BuildOnly

# Collect imported DLLs recursively; system components stay on Windows.
function Copy-Imports([string[]]$Files, [string]$BinDir, [string]$OutputDir) {
    $seen = @{}
    $queue = New-Object 'System.Collections.Generic.Queue[string]'
    foreach ($file in $Files) { $queue.Enqueue($file) }
    while ($queue.Count) {
        $file = $queue.Dequeue()
        $imports = & "$QtBin\objdump.exe" -p $file
        if ($LASTEXITCODE) { throw "Cannot inspect $file" }
        foreach ($entry in $imports) {
            if ($entry -notmatch 'DLL Name:\s*(\S+)') { continue }
            $name = $Matches[1]
            if ($seen.ContainsKey($name)) { continue }
            $seen[$name] = $true
            $dependency = Join-Path $BinDir $name
            if (!(Test-Path -LiteralPath $dependency)) {
                if ($name -match '^(api|ext)-ms-' -or (Test-Path "$env:SystemRoot\System32\$name")) { continue }
                throw "Unresolved DLL $name for $file"
            }
            Copy-Item -LiteralPath $dependency -Destination $OutputDir
            $queue.Enqueue($dependency)
        }
    }
}

$stage = Join-Path (Resolve-Path -LiteralPath $BuildDir).Path ('package-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    $appName = 'KieY-RC-windows-x64'
    $app = Join-Path $stage $appName
    New-Item -ItemType Directory -Force $app, "$app\media", "$app\licenses", $Destination | Out-Null
    Copy-Item -LiteralPath "$BuildDir\kiey-rc.exe", "$root\LICENSE" -Destination $app
    $roots = @("$app\kiey-rc.exe")
    $pluginNames = @('platforms\qwindows.dll', 'iconengines\qsvgicon.dll', 'imageformats\qsvg.dll')
    foreach ($plugin in $pluginNames) {
        $target = Join-Path $app $plugin
        New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
        Copy-Item -LiteralPath (Join-Path $plugins $plugin) -Destination $target
        $roots += $target
    }
    Set-Content -LiteralPath "$app\qt.conf" -Encoding ascii -Value "[Paths]","Plugins=."

    Copy-Imports $roots $QtBin $app
    Copy-Item -LiteralPath "$ffbin\ffmpeg.exe", "$ffbin\ffprobe.exe" -Destination "$app\media"
    Copy-Imports @("$ffbin\ffmpeg.exe", "$ffbin\ffprobe.exe") $ffbin "$app\media"
    New-Item -ItemType Directory "$app\licenses\FFmpeg" | Out-Null
    Copy-Item -LiteralPath "$ffroot\LICENSE", "$ffroot\README.txt" -Destination "$app\licenses\FFmpeg"

    # Include upstream notices for the Qt plugins and their actual runtime libraries.
    $qtFiles = @(Get-ChildItem -LiteralPath $app -Filter '*.dll' | ForEach-Object { "$QtBin\$($_.Name)" })
    $qtFiles += @($pluginNames | ForEach-Object { Join-Path $plugins $_ })
    $paths = @($qtFiles | ForEach-Object { '/ucrt64' + $_.Substring($prefix.Length).Replace('\','/') })
    $packages = & $pacman -Qqo -- @paths | Sort-Object -Unique
    if ($LASTEXITCODE -or !$packages) { throw 'Could not identify runtime packages' }
    $versions = & $pacman -Q -- @packages
    if ($LASTEXITCODE) { throw 'Could not identify runtime versions' }
    $versions | Set-Content -LiteralPath "$app\licenses\MSYS2-packages.txt" -Encoding utf8
    foreach ($package in $packages) {
        $notices = & $pacman -Qlq $package | Where-Object { $_ -match '/share/(licenses/[^/]+/[^/]+|icu/[^/]+/LICENSE)$' }
        if ($LASTEXITCODE) { throw "Could not list notices for $package" }
        foreach ($notice in $notices) {
            $relative = $notice.Substring($notice.IndexOf('/share/') + 7) -replace '^licenses/', ''
            $origin = Join-Path $prefix $notice.Substring('/ucrt64/'.Length)
            $target = Join-Path "$app\licenses" $relative
            New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
            Copy-Item -LiteralPath $origin -Destination $target
        }
    }
    $version = [regex]::Match((Get-Content "$root\CMakeLists.txt" -Raw), 'project\(KieY-RC VERSION ([\d.]+)').Groups[1].Value
    if (!$version) { throw 'Cannot read the project version' }
    $binary = "$appName.zip"
    $source = "KieY-RC-$version-windows-source.zip"
    & $tar -acf "$stage\$binary" -C $stage $appName
    if ($LASTEXITCODE) { throw 'Binary archive failed' }
    $sourceFiles = @('CMakeLists.txt', 'LICENSE', 'README.md', 'README.en.md', 'run.sh', 'run.ps1',
                     '.clang-format', '.gitattributes', '.gitignore', 'assets', 'src', 'tests', 'docs', 'windows')
    & $tar -acf "$stage\$source" '--exclude=*.log' '--exclude=Thumbs.db' '--exclude=Desktop.ini' -C $root @sourceFiles
    if ($LASTEXITCODE) { throw 'Source archive failed' }
    $checksums = foreach ($name in $binary, $source) {
        $hash = (Get-FileHash -LiteralPath "$stage\$name" -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash  $name"
        Copy-Item -LiteralPath "$stage\$name" -Destination $Destination -Force
    }
    $checksums | Set-Content -LiteralPath "$Destination\SHA256SUMS-windows.txt" -Encoding ascii
} finally {
    # This invocation created the private staging directory above.
    Remove-Item -LiteralPath $stage -Recurse -Force
}
Write-Output "Windows artifacts: $Destination"
