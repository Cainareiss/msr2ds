# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the real native sources for UWP; no runtime-link probe is used.
param(
    [Parameter(Mandatory = $true)][string]$WindowsSdkVersion,
    [Parameter(Mandatory = $true)][string]$ZstdSource,
    [Parameter(Mandatory = $true)][string]$VulkanHeaders,
    [string]$WindowsSdkRoot = (Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10"),
    [switch]$TestPica,
    [string]$ZlibSource = "",
    [string]$PngSource = "",
    [string]$BuildRoot = (Join-Path $PSScriptRoot "..\build-uwp-runtime"),
    [ValidateSet("Debug", "Release")][string]$Configuration = "Release"
)
$ErrorActionPreference = "Stop"
$BuildRoot = [IO.Path]::GetFullPath($BuildRoot)
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$ZstdSource = (Resolve-Path -LiteralPath $ZstdSource).Path
$VulkanHeaders = (Resolve-Path -LiteralPath $VulkanHeaders).Path
if (-not (Test-Path (Join-Path $ZstdSource "lib\zstd.h"))) { throw "ZstdSource must contain lib/zstd.h" }
if (-not (Test-Path (Join-Path $VulkanHeaders "include\vulkan\vulkan.h"))) { throw "VulkanHeaders must be the header repository root" }
$cppwinrt = Join-Path $WindowsSdkRoot "Include\$WindowsSdkVersion\cppwinrt"
if (-not (Test-Path (Join-Path $cppwinrt "winrt\base.h"))) { throw "The selected SDK has no C++/WinRT headers: $cppwinrt" }

# Import the UWP compiler environment into this process, without printing its
# contents. Ninja needs the SDK tools/includes and the Store version of the CRT.
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or -not $vs) { throw "Visual C++ build tools were not found" }
$vcvarsall = Join-Path $vs 'VC\Auxiliary\Build\vcvarsall.bat'
$developerEnvironment = & $env:ComSpec /d /s /c "call `"$vcvarsall`" x64 uwp $WindowsSdkVersion >nul && set"
if ($LASTEXITCODE -ne 0) { throw "Cannot initialize the x64 UWP developer environment" }
foreach ($entry in $developerEnvironment) {
    if ($entry -match '^([^=]+)=(.*)$') {
        [Environment]::SetEnvironmentVariable($matches[1], $matches[2], 'Process')
    }
}
$storeCrt = Join-Path $env:VCToolsInstallDir 'lib\x64\store'
if (-not (Test-Path -LiteralPath $storeCrt)) { throw "The Visual C++ UWP CRT is missing: $storeCrt" }
$env:LIB = "$storeCrt;$env:LIB"
$clang = @(
    (Join-Path $vs 'VC\Tools\Llvm\x64\bin\clang-cl.exe'),
    (Join-Path $vs 'VC\Tools\Llvm\bin\clang-cl.exe'),
    (Join-Path $env:ProgramFiles 'LLVM\bin\clang-cl.exe')
) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if (-not $clang) { throw "clang-cl was not found; install the Visual Studio LLVM tools" }
$ninjaCommand = Get-Command ninja -ErrorAction SilentlyContinue
$ninja = if ($ninjaCommand) { $ninjaCommand.Source } else { Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe' }
if (-not (Test-Path -LiteralPath $ninja)) { throw "Ninja was not found" }
$linker = (Get-Command link.exe -ErrorAction Stop).Source
$archiver = (Get-Command lib.exe -ErrorAction Stop).Source
$resourceCompiler = (Get-Command rc.exe -ErrorAction Stop).Source
New-Item -ItemType Directory -Force -Path $BuildRoot | Out-Null
& $clang --version
# Execute the pthread/time/config primitives on the Windows runner. This small
# console harness uses UWP API headers but is not an AppContainer or game boot.
& (Join-Path $PSScriptRoot 'compat\test_windows.ps1') -Compiler $clang -BuildRoot (Join-Path $BuildRoot 'platform-tests')
& (Join-Path $PSScriptRoot 'tests\test_boot_log.ps1') -Compiler $clang -BuildRoot (Join-Path $BuildRoot 'boot-tests') 2>&1 |
    Tee-Object -FilePath (Join-Path $BuildRoot 'boot-log-test.log')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$cmakeArgs = @("-S", "$repo\native", "-B", $BuildRoot, "-G", "Ninja",
    "-DCMAKE_TOOLCHAIN_FILE=$repo/uwp/cmake/windowsstore-clangcl.cmake",
    "-DCMAKE_BUILD_TYPE=$Configuration", "-DCMAKE_C_COMPILER=$clang", "-DCMAKE_CXX_COMPILER=$clang",
    "-DCMAKE_MAKE_PROGRAM=$ninja", "-DCMAKE_LINKER=$linker", "-DCMAKE_AR=$archiver", "-DCMAKE_RC_COMPILER=$resourceCompiler",
    "-DMSR_FXC=$WindowsSdkRoot\bin\$WindowsSdkVersion\x64\fxc.exe"
    "-DCMAKE_SYSTEM_VERSION=$WindowsSdkVersion", "-DMSR_ZSTD_SOURCE=$ZstdSource",
    "-DMSR_VULKAN_HEADERS_INCLUDE=$VulkanHeaders/include", "-DMSR_CPPWINRT_INCLUDE=$cppwinrt")
if ($ZlibSource) { $cmakeArgs += "-DMSR_ZLIB_SOURCE=$((Resolve-Path -LiteralPath $ZlibSource).Path)" }
if ($PngSource) {
    if (-not $ZlibSource) { throw "PngSource requires ZlibSource in a UWP build" }
    $cmakeArgs += "-DMSR_PNG_SOURCE=$((Resolve-Path -LiteralPath $PngSource).Path)"
}
# CMake writes compiler paths into generated .cmake files. Forward slashes
# prevent SDK paths such as C:\Program Files from becoming escape sequences.
$cmakeArgs = @($cmakeArgs | ForEach-Object { $_.Replace('\', '/') })
& cmake @cmakeArgs 2>&1 | Tee-Object -FilePath (Join-Path $BuildRoot 'runtime-configure.log')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
# Compile independent units after a failure so one CI run reports the complete
# porting error set. Ninja still returns failure when any unit does not build.
& cmake --build $BuildRoot --config $Configuration --target msr-native --parallel 2 -- -k 0 2>&1 |
    Tee-Object -FilePath (Join-Path $BuildRoot 'runtime-build.log')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$libraries = @(Get-Content -LiteralPath (Join-Path $BuildRoot "msr-uwp-link-$Configuration.txt") | Where-Object { $_.Trim() })
if ($libraries.Count -lt 4) { throw "Runtime dependency export is incomplete" }
foreach ($library in $libraries) {
    if ([IO.Path]::IsPathRooted($library) -and -not (Test-Path -LiteralPath $library)) {
        throw "The real runtime build did not produce $library"
    }
}
$props = Join-Path $BuildRoot "msr-uwp-runtime-$Configuration.props"
$settings = [Xml.XmlWriterSettings]::new()
$settings.Indent = $true
$writer = [Xml.XmlWriter]::Create($props, $settings)
try {
    $msbuildNamespace = "http://schemas.microsoft.com/developer/msbuild/2003"
    $writer.WriteStartDocument()
    $writer.WriteStartElement("Project", $msbuildNamespace)
    $writer.WriteStartElement("PropertyGroup", $msbuildNamespace)
    $writer.WriteElementString("MSRRuntimeLibrary", $msbuildNamespace, $libraries[0])
    $writer.WriteElementString("MSRRuntimeDependencies", $msbuildNamespace, ($libraries[1..($libraries.Count - 1)] -join ";"))
    $writer.WriteEndElement()
    $writer.WriteEndElement()
    $writer.WriteEndDocument()
} finally { $writer.Dispose() }
Write-Host "Real UWP runtime and dependencies compiled. Host link properties: $props"
Write-Host "Game boot, data loading and hardware behavior have not been exercised."

if ($TestPica) {
    & (Join-Path $PSScriptRoot 'tests\test_pica_dx12.ps1') -Compiler $clang -BuildRoot $BuildRoot -Configuration $Configuration 2>&1 |
        Tee-Object -FilePath (Join-Path $BuildRoot 'pica-dx12-test.log')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
