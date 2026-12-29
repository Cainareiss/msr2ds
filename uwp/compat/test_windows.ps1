# SPDX-License-Identifier: GPL-3.0-or-later
# Exercise the same platform sources with UWP API declarations in a desktop
# console process. This is not an AppContainer deployment or device/audio test.
param(
    [string]$Compiler = 'clang-cl',
    [string]$BuildRoot = '',
    [ValidateRange(5, 120)][int]$TimeoutSeconds = 30
)
$ErrorActionPreference = 'Stop'
$temporary = [string]::IsNullOrWhiteSpace($BuildRoot)
if ($temporary) {
    $BuildRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('msr-platform-tests-' + [guid]::NewGuid().ToString('N'))
}
$output = (New-Item -ItemType Directory -Force -Path $BuildRoot).FullName
$exe = Join-Path $output 'msr-platform-tests.exe'
$compilerPath = (Get-Command $Compiler -ErrorAction Stop).Source
$savedLib = $env:LIB
if ([string]::IsNullOrWhiteSpace($env:VCToolsInstallDir)) { throw 'Run this test from the Visual C++ x64 developer environment' }
$desktopCrt = Join-Path $env:VCToolsInstallDir 'lib\x64'
if (-not (Test-Path -LiteralPath (Join-Path $desktopCrt 'msvcrt.lib'))) {
    throw "The Visual C++ desktop CRT is missing: $desktopCrt"
}
$arguments = @(
    '/nologo', '/std:c++17', '/MD', '/EHa', '/UNDEBUG',
    '/DWINAPI_FAMILY=WINAPI_FAMILY_APP', '/D_WIN32_WINNT=0x0A00',
    '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/D_CRT_SECURE_NO_WARNINGS',
    ('/I' + $PSScriptRoot), ('/Fo' + $output + '\'), ('/Fe' + $exe),
    (Join-Path $PSScriptRoot 'platform_tests.cpp'),
    (Join-Path $PSScriptRoot 'pthread.cpp'),
    (Join-Path $PSScriptRoot 'posix.cpp'),
    '/link', '/SUBSYSTEM:CONSOLE', '/STACK:67108864', 'WindowsApp.lib'
)
try {
    # Only this executable uses the desktop CRT so the runner can launch it
    # outside a package. The real runtime build gets its Store LIB path back.
    $otherLibraries = @($savedLib -split ';' | Where-Object { $_ -and $_ -notmatch '(?i)[\\/]store([\\/]|$)' })
    $env:LIB = (@($desktopCrt) + $otherLibraries) -join ';'
    Write-Host 'Testing UWP platform primitives in a desktop CRT console harness'
    & $compilerPath @arguments
    if ($LASTEXITCODE -ne 0) { throw "UWP platform test compilation failed ($LASTEXITCODE)" }
    $process = Start-Process -FilePath $exe -NoNewWindow -PassThru
    try {
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "UWP platform primitive tests exceeded ${TimeoutSeconds}s"
        }
        $process.WaitForExit()
        if ($process.ExitCode -ne 0) { throw "UWP platform primitive tests failed ($($process.ExitCode))" }
    } finally { $process.Dispose() }
} finally {
    $env:LIB = $savedLib
    if ($temporary) { Remove-Item -LiteralPath $output -Recurse -Force }
}
