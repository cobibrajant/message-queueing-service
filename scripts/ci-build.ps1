# Build (x64 Debug i Release, upozorenja = greske) i pokretanje unit testova.
# Pokretanje iz bilo kog foldera:  ./scripts/ci-build.ps1
# Projekti se grade pojedinacno (.vcxproj), pa ne zavisi od podrske za .slnx u instaliranom MSBuild-u.
# PlatformToolset se bira prema instaliranom Visual Studio-u: VS 2026 -> v145, VS 2022 -> v143.

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $root

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) { Write-Host '::error::vswhere nije pronadjen (Visual Studio nije instaliran)'; exit 1 }

$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { $msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1 }
if (-not $msbuild) { Write-Host '::error::MSBuild nije pronadjen'; exit 1 }

$vsMajor = [int]((& $vswhere -latest -products * -property installationVersion) -split '\.')[0]
$toolset = if ($vsMajor -ge 18) { 'v145' } else { 'v143' }
Write-Host "MSBuild: $msbuild"
Write-Host "Visual Studio $vsMajor, PlatformToolset $toolset"

# projekti koji se grade (biblioteke se grade preko referenci)
$apps = 'Service1', 'Service2', 'SenderClient', 'ReceiverClient', 'Tests', 'StressTests'

foreach ($cfg in 'Debug', 'Release') {
    Write-Host "::group::Build x64 $cfg"
    foreach ($p in $apps) {
        & $msbuild "$p\$p.vcxproj" "-p:Configuration=$cfg" '-p:Platform=x64' "-p:PlatformToolset=$toolset" -warnaserror -nologo -v:minimal -m
        if ($LASTEXITCODE -ne 0) { Write-Host "::error::build nije prosao: $p ($cfg)"; exit 1 }
    }
    Write-Host '::endgroup::'

    $exe = Get-ChildItem -Path $root -Recurse -Filter Tests.exe |
           Where-Object { $_.FullName -like "*\x64\$cfg\Tests.exe" } | Select-Object -First 1
    if (-not $exe) { Write-Host "::error::Tests.exe nije pronadjen ($cfg)"; exit 1 }
    Write-Host "Testovi ($cfg): $($exe.FullName)"
    & $exe.FullName
    if ($LASTEXITCODE -ne 0) { Write-Host "::error::testovi nisu prosli ($cfg)"; exit 1 }
}

Write-Host 'Build i testovi: OK'
exit 0
