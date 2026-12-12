# Build the x64 application and optionally test it with generated data.
param([switch]$Test)
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Install Visual Studio C++ build tools for x64.' }
$vc = (Get-ChildItem -LiteralPath "$vs\VC\Tools\MSVC" -Directory | Sort-Object { [Version]$_.Name } -Descending | Select-Object -First 1).FullName
$kit = (Get-ItemProperty -LiteralPath 'HKLM:\SOFTWARE\Microsoft\Windows Kits\Installed Roots').KitsRoot10
$version = (Get-ChildItem -LiteralPath "$kit\Include" -Directory | Where-Object { Test-Path -LiteralPath "$($_.FullName)\um\Windows.h" } | Sort-Object { [Version]$_.Name } -Descending | Select-Object -First 1).Name
$headers = "$kit\Include\$version"
$libs = "$kit\Lib\$version"
$out = Join-Path $PSScriptRoot 'build'
$null = New-Item -ItemType Directory -Path $out -Force
$oldInclude = $env:INCLUDE
$oldLib = $env:LIB
Push-Location -LiteralPath $out
try {
    $env:INCLUDE = "$vc\include;$headers\um;$headers\shared;$headers\ucrt;$headers\winrt"
    $env:LIB = "$vc\lib\x64;$libs\um\x64;$libs\ucrt\x64"
    & "$vc\bin\Hostx64\x64\cl.exe" /nologo /EHsc /O2 /W4 /MT /utf-8 /std:c++17 /permissive- /D_WIN32_WINNT=0x0A00 "$PSScriptRoot\TaskbarMeter.cpp" /Fe:TaskbarMeter.exe /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    Get-Item -LiteralPath "$out\TaskbarMeter.exe" | Select-Object FullName,Length
    if ($Test) {
        & "$vc\bin\Hostx64\x64\cl.exe" /nologo /EHsc /O2 /W4 /MT /utf-8 /std:c++17 /D_WIN32_WINNT=0x0A00 "$PSScriptRoot\tests\MeterTests.cpp" /Fe:MeterTests.exe /link /SUBSYSTEM:CONSOLE
        if ($LASTEXITCODE -ne 0) { throw 'Test compilation failed.' }
        & .\MeterTests.exe
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed.' }
    }
} finally {
    $env:INCLUDE = $oldInclude
    $env:LIB = $oldLib
    Pop-Location
}
