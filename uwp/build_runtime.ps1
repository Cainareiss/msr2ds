# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the real native sources for UWP; no runtime-link probe is used.
param(
    [Parameter(Mandatory = $true)][string]$WindowsSdkVersion,
    [Parameter(Mandatory = $true)][string]$ZstdSource,
    [Parameter(Mandatory = $true)][string]$VulkanHeaders,
    [string]$WindowsSdkRoot = (Join-Path ${env:ProgramFiles(x86)} "Windows Kits\10"),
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
$cmakeArgs = @("-S", "$repo\native", "-B", $BuildRoot, "-G", "Visual Studio 17 2022", "-A", "x64", "-T", "ClangCL",
    "-DCMAKE_TOOLCHAIN_FILE=$repo/uwp/cmake/windowsstore-clangcl.cmake",
    "-DCMAKE_SYSTEM_VERSION=$WindowsSdkVersion", "-DMSR_ZSTD_SOURCE=$ZstdSource",
    "-DMSR_VULKAN_HEADERS_INCLUDE=$VulkanHeaders/include", "-DMSR_CPPWINRT_INCLUDE=$cppwinrt")
if ($ZlibSource) { $cmakeArgs += "-DMSR_ZLIB_SOURCE=$((Resolve-Path -LiteralPath $ZlibSource).Path)" }
if ($PngSource) {
    if (-not $ZlibSource) { throw "PngSource requires ZlibSource in a UWP build" }
    $cmakeArgs += "-DMSR_PNG_SOURCE=$((Resolve-Path -LiteralPath $PngSource).Path)"
}
& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& cmake --build $BuildRoot --config $Configuration --target msr-native --parallel 2 -- "/bl:$BuildRoot\runtime.binlog"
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
