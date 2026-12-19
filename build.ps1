param([string]$ViceHookSdkDir)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
if (-not $ViceHookSdkDir) { $ViceHookSdkDir = $env:VICEHOOK_SDK }
if (-not $ViceHookSdkDir) {
    $candidates = @(
        (Join-Path $root 'SDK'),
        (Join-Path (Split-Path -Parent $root) 'ViceHook-0.19.0\SDK'),
        (Join-Path $env:USERPROFILE 'Downloads\ViceHook-0.19.0\SDK')
    )
    foreach ($candidate in $candidates) {
        if ((Test-Path (Join-Path $candidate 'inc\main.h')) -and (Test-Path (Join-Path $candidate 'lib\ViceHook.lib'))) {
            $ViceHookSdkDir = $candidate
            break
        }
    }
}
if (-not $ViceHookSdkDir) {
    throw 'ViceHook SDK not found. Local builds need SDK\inc\main.h and SDK\lib\ViceHook.lib. For a small PC download, use the GitHub Actions cloud build instead.'
}
if (-not (Test-Path (Join-Path $ViceHookSdkDir 'inc\main.h')) -or -not (Test-Path (Join-Path $ViceHookSdkDir 'lib\ViceHook.lib'))) {
    throw "Invalid ViceHook SDK directory: $ViceHookSdkDir"
}
cmake -S $root -B (Join-Path $root 'build') -G 'Visual Studio 17 2022' -A x64 "-DVICEHOOK_SDK=$ViceHookSdkDir"
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
cmake --build (Join-Path $root 'build') --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed.' }
Write-Host "Built: $(Join-Path $root 'build\Release\GTA6MapBlips.asi')" -ForegroundColor Green
