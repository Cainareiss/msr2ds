# SPDX-License-Identifier: GPL-3.0-or-later
# Test startup diagnostics with UWP API declarations in a desktop console.
# This does not establish Xbox/AppContainer activation or pre-main coverage.
param([string]$Compiler = 'clang-cl', [string]$BuildRoot = '')
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($env:VCToolsInstallDir)) { throw 'Run from the Visual C++ x64 developer environment' }
if ([string]::IsNullOrWhiteSpace($BuildRoot)) {
    $BuildRoot = Join-Path $env:TEMP ('msr-boot-tests-' + [guid]::NewGuid().ToString('N'))
}
$output = (New-Item -ItemType Directory -Force -Path $BuildRoot).FullName
$exe = Join-Path $output 'boot-log-tests.exe'
$state = Join-Path $output ('state-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $state | Out-Null
$desktopCrt = Join-Path $env:VCToolsInstallDir 'lib\x64'
$savedLib = $env:LIB
try {
    $other = @($savedLib -split ';' | Where-Object { $_ -and $_ -notmatch '(?i)[\\/]store([\\/]|$)' })
    $env:LIB = (@($desktopCrt) + $other) -join ';'
    # Production logger is compiled with Store-only API declarations. The
    # desktop harness needs desktop error-mode constants to suppress WER UI in
    # deliberately crashing child processes; those flags never enter the host.
    $logObject = Join-Path $output 'boot-log-app.obj'
    & $Compiler /nologo /std:c++17 /MD /EHsc /W4 /utf-8 `
        /DWINAPI_FAMILY=WINAPI_FAMILY_APP /D_WIN32_WINNT=0x0A00 /DNOMINMAX /DWIN32_LEAN_AND_MEAN `
        "/Fo$logObject" /c (Join-Path $PSScriptRoot '..\boot_log.cpp')
    if ($LASTEXITCODE -ne 0) { throw 'Store-API boot logger compilation failed' }
    & $Compiler /nologo /std:c++17 /MD /EHsc /UNDEBUG /W4 /utf-8 `
        /D_WIN32_WINNT=0x0A00 /DNOMINMAX /DWIN32_LEAN_AND_MEAN `
        "/Fo$output\" "/Fe$exe" (Join-Path $PSScriptRoot 'boot_log_tests.cpp') `
        $logObject /link /SUBSYSTEM:CONSOLE WindowsApp.lib
    if ($LASTEXITCODE -ne 0) { throw 'Boot log test harness compilation failed' }
    & $exe $state
    if ($LASTEXITCODE -ne 0) { throw 'Boot log persistence test failed' }
    foreach ($kind in 'terminate','exception') {
        $dir = (New-Item -ItemType Directory -Path (Join-Path $output ($kind + '-' + [guid]::NewGuid().ToString('N')))).FullName
        $process = Start-Process -FilePath $exe -ArgumentList @(('--' + $kind), ('"' + $dir + '"')) -NoNewWindow -PassThru
        try {
            if (-not $process.WaitForExit(30000)) { $process.Kill(); $process.WaitForExit(); throw "Boot $kind test timed out" }
            $process.WaitForExit()
            if ($process.ExitCode -eq 0) { throw "Forced $kind unexpectedly succeeded" }
        } finally { $process.Dispose() }
        $text = Get-Content (Join-Path $dir 'boot.log') -Raw
        $marker = if ($kind -eq 'terminate') { 'std::terminate' } else { 'unhandled exception code=0xE0421001' }
        if (-not $text.Contains($marker)) { throw "Missing durable $kind record" }
        Write-Host "PASS durable $kind crash record"
    }
} finally { $env:LIB = $savedLib }
