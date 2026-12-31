# Shared by the build and packaging entry points. These functions do not change PATH.
function Resolve-QtBin {
    param([string]$Directory)
    if (!$Directory) {
        $local = Join-Path $env:LOCALAPPDATA 'KieY-RC-build\msys64\ucrt64\bin'
        $candidates = @($local, 'C:\msys64\ucrt64\bin') + ($env:Path -split ';')
        foreach ($candidate in $candidates) {
            if ($candidate -and (Test-Path -LiteralPath "$candidate\Qt6Core.dll" -PathType Leaf)) {
                $Directory = $candidate
                break
            }
        }
    }
    if (!$Directory -or !(Test-Path -LiteralPath "$Directory\Qt6Core.dll" -PathType Leaf)) {
        throw 'MSYS2 UCRT64 Qt 6 not found. Specify -QtBin. See README.md.'
    }
    return (Resolve-Path -LiteralPath $Directory).Path
}

function Resolve-FFmpegBin {
    param([string]$Directory)
    if (!$Directory) {
        $command = Get-Command ffmpeg.exe -CommandType Application -ErrorAction SilentlyContinue
        if (!$command) { throw 'FFmpeg not found. Specify -FFmpegBin. See README.md.' }
        $file = Get-Item -LiteralPath $command.Source
        # A WinGet alias can be a symlink outside the distribution's bin folder.
        if ($file.LinkType -eq 'SymbolicLink' -and $file.Target) {
            $target = @($file.Target)[0]
            if (![IO.Path]::IsPathRooted($target)) { $target = Join-Path $file.DirectoryName $target }
            $file = Get-Item -LiteralPath $target
        }
        $Directory = $file.DirectoryName
    }
    foreach ($name in 'ffmpeg.exe', 'ffprobe.exe') {
        if (!(Test-Path -LiteralPath "$Directory\$name" -PathType Leaf)) {
            throw "Missing $name in $Directory. Specify -FFmpegBin."
        }
    }
    return (Resolve-Path -LiteralPath $Directory).Path
}
