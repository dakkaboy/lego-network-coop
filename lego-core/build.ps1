param(
    [Parameter(Mandatory)][string]$NgxSdk,
    [string]$BuildDirectory = 'D:\Dev\build\coop-lego\lego-core',
    [string]$OutputDirectory,
    [string]$MultiplayerDll,
    [string]$CMake = 'cmake',
    [string]$Zig = 'zig'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$work = [IO.Path]::GetFullPath($BuildDirectory)
if (!$OutputDirectory) { $OutputDirectory = Join-Path $work 'package' }
$out = [IO.Path]::GetFullPath($OutputDirectory)
$sdk = (Resolve-Path -LiteralPath $NgxSdk).Path
if (!(Get-Command $CMake -ErrorAction SilentlyContinue) -and $CMake -eq 'cmake') {
    $locator = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $CMake = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.CMake.Project -find 'Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe' | Select-Object -First 1
}
if (!$CMake) { throw 'CMake is required. Pass its path with -CMake.' }
function Run([string]$executable, [string[]]$arguments) {
    & $executable @arguments
    if ($LASTEXITCODE -ne 0) { throw "$executable exited with $LASTEXITCODE" }
}
New-Item $work,$out -ItemType Directory -Force | Out-Null
Push-Location (Join-Path $root 'games/lego-star-wars-iii')
try { Run $Zig @('build','dll','--prefix',"$work/game") } finally { Pop-Location }
Run $CMake @('-S',"$root/mods/dlss/transport",'-B',"$work/x86",'-G','Visual Studio 17 2022','-A','Win32')
Run $CMake @('--build',"$work/x86",'--config','Release')
Run $CMake @('-S',"$root/mods/dlss",'-B',"$work/x64",'-G','Visual Studio 17 2022','-A','x64',"-DNGX_SDK=$sdk")
Run $CMake @('--build',"$work/x64",'--config','Release','--target','lego-dlaa-gpu')
if (!$MultiplayerDll) { $MultiplayerDll = "$work/game/bin/clonewars-camera.dll" }
$files = [ordered]@{
    'd3d9.dll' = "$work/game/bin/d3d9.dll"
    'mods/multiplayer/clonewars-camera.dll' = $MultiplayerDll
    'mods/visual-enhancements/lego-graphics-menu.dll' = "$work/x86/Release/lego-graphics-menu.dll"
    'mods/visual-enhancements/lego-scene-transport.dll'  = "$work/x86/Release/lego-scene-transport.dll"
    'mods/visual-enhancements/lego-dlaa-gpu.exe' = "$work/x64/Release/lego-dlaa-gpu.exe"
    'mods/visual-enhancements/nvngx_dlss.dll' = "$work/x64/Release/nvngx_dlss.dll"
    'mods/visual-enhancements/nvngx_dlssg.dll' = "$work/x64/Release/nvngx_dlssg.dll"
    'lego-core.example.ini' = "$PSScriptRoot/lego-core.ini"
    'LEGO-Core.txt' = "$PSScriptRoot/install.txt"
    'mods/multiplayer/mod.ini' = "$root/mods/multiplayer/mod.ini"
    'mods/visual-enhancements/mod.ini' = "$root/mods/visual-enhancements/mod.ini"
    'LICENSE' = "$root/LICENSE"
    'THIRD_PARTY_NOTICES' = "$root/THIRD_PARTY_NOTICES"
    'NVIDIA-DLSS-LICENSE.txt' = "$sdk/LICENSE.txt"
}
foreach ($entry in $files.GetEnumerator()) {
    $target = Join-Path $out $entry.Key
    New-Item (Split-Path $target) -ItemType Directory -Force | Out-Null
    Copy-Item -LiteralPath $entry.Value -Destination $target -Force
}
$archive = Join-Path $work 'LEGO-Core-Clone-Wars-local.zip'
$zip = [IO.Compression.ZipArchive]::new([IO.File]::Create($archive), 'Create')
try {
    foreach ($name in $files.Keys) {
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Join-Path $out $name), $name) | Out-Null
    }
} finally { $zip.Dispose() }
Get-FileHash -LiteralPath $archive
