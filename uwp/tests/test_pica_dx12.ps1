# SPDX-License-Identifier: GPL-3.0-or-later
# Run the UWP runtime's compiled PICA path on the D3D12 WARP adapter. The
# console harness uses desktop CRT startup so it runs outside an AppContainer.
param(
    [Parameter(Mandatory = $true)][string]$BuildRoot,
    [string]$Compiler = 'clang-cl',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [ValidateRange(5, 300)][int]$TimeoutSeconds = 120
)
$ErrorActionPreference = 'Stop'
$compilerPath = (Get-Command $Compiler -ErrorAction Stop).Source
$BuildRoot = (Resolve-Path -LiteralPath $BuildRoot).Path
$export = Join-Path $BuildRoot "msr-uwp-link-$Configuration.txt"
$libraries = @(Get-Content -LiteralPath $export | Where-Object { $_.Trim() })
if ($libraries.Count -lt 4) { throw "Runtime dependency export is incomplete: $export" }
foreach ($library in $libraries) {
    if ([IO.Path]::IsPathRooted($library) -and -not (Test-Path -LiteralPath $library -PathType Leaf)) {
        throw "Missing runtime library: $library"
    }
}
foreach ($systemLibrary in 'dxgi.lib', 'd3d12.lib', 'WindowsApp.lib', 'xaudio2.lib', 'windowscodecs.lib') {
    if ($libraries -notcontains $systemLibrary) { $libraries += $systemLibrary }
}

if ([string]::IsNullOrWhiteSpace($env:VCToolsInstallDir)) { throw 'Run from the Visual C++ x64 developer environment' }
$desktopCrt = Join-Path $env:VCToolsInstallDir 'lib\x64'
$crtLibrary = if ($Configuration -eq 'Debug') { 'msvcrtd.lib' } else { 'msvcrt.lib' }
if (-not (Test-Path -LiteralPath (Join-Path $desktopCrt $crtLibrary))) {
    throw "The Visual C++ desktop CRT is missing: $desktopCrt"
}
$crtFlag = if ($Configuration -eq 'Debug') { '/MDd' } else { '/MD' }
$output = (New-Item -ItemType Directory -Force -Path (Join-Path $BuildRoot 'pica-tests')).FullName
$exe = Join-Path $output 'pica-dx12-tests.exe'
$arguments = @(
    '/nologo', '/std:c++20', $crtFlag, '/EHsc', '/UNDEBUG',
    '/D_WIN32_WINNT=0x0A00', '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN',
    ('/I' + (Split-Path -Parent $PSScriptRoot)), ('/I' + (Join-Path $PSScriptRoot '../../src')), ('/Fo' + $output + '\'), ('/Fe' + $exe),
    (Join-Path $PSScriptRoot 'pica_dx12_tests.cpp'),
    '/link', '/SUBSYSTEM:CONSOLE', '/STACK:67108864', '/INCREMENTAL:NO', '/OPT:REF'
) + $libraries
$savedLib = $env:LIB
try {
    $otherLibraries = @($savedLib -split ';' | Where-Object { $_ -and $_ -notmatch '(?i)[\\/]store([\\/]|$)' })
    $env:LIB = (@($desktopCrt) + $otherLibraries) -join ';'
    # Runs independently of the native runtime and fixture initialization.
    $startupExe = Join-Path $output 'startup-graphics-tests.exe'
    $startupArgs = @(
        '/nologo', '/std:c++20', $crtFlag, '/EHsc', '/UNDEBUG',
        '/D_WIN32_WINNT=0x0A00', '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN',
        ('/Fo' + $output + '\'), ('/Fe' + $startupExe),
        (Join-Path $PSScriptRoot 'startup_graphics_tests.cpp'),
        '/link', '/SUBSYSTEM:CONSOLE', '/INCREMENTAL:NO', '/OPT:REF', 'd3d12.lib'
    )
    & $compilerPath @startupArgs
    if ($LASTEXITCODE -ne 0) { throw "DX12 startup test build failed ($LASTEXITCODE)" }
    & $startupExe 2>&1 | Tee-Object -FilePath (Join-Path $BuildRoot 'startup-graphics-test.log')
    if ($LASTEXITCODE -ne 0) { throw "DX12 startup tests failed ($LASTEXITCODE)" }
    Write-Host "Testing the $Configuration native PICA runtime with D3D12 WARP (minimum feature level 11.0)"
    & $compilerPath @arguments
    if ($LASTEXITCODE -ne 0) { throw "PICA D3D12 test build failed ($LASTEXITCODE)" }
    foreach ($tag in @('', '-unflipped')) {
    $report = Join-Path $BuildRoot "pica-warp$tag.log"
    $diagnostics = Join-Path $BuildRoot "pica-warp$tag-stderr.log"
    $extra = @{}
    if ($tag) { $extra.ArgumentList = '--pack-unflipped' }
    $process = Start-Process @extra -FilePath $exe -WorkingDirectory $output -NoNewWindow -PassThru -RedirectStandardOutput $report -RedirectStandardError $diagnostics
    try {
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "PICA D3D12 tests exceeded ${TimeoutSeconds}s"
        }
        $process.WaitForExit()
        Get-Content $report, $diagnostics
        if ($process.ExitCode -ne 0) { throw "PICA D3D12 tests failed ($($process.ExitCode))" }
    } finally { $process.Dispose() }
    }
} finally {
    $env:LIB = $savedLib
}
