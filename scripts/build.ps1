<#
.SYNOPSIS
    Configures and builds Opticmos with the MSVC toolchain (no need to open a
    "Developer PowerShell" first).

.EXAMPLE
    scripts/build.ps1                     # Release build
    scripts/build.ps1 -Config debug -Test # Debug build + run the test suite
#>
[CmdletBinding()]
param(
    [ValidateSet('debug', 'release', 'relwithdebinfo')]
    [string]$Config = 'release',
    [switch]$Test,
    [switch]$Clean,
    [string[]]$CMakeArgs = @()
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio 2022 with the "Desktop development with C++" workload is required.' }
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}

if (-not (Test-Path (Join-Path $root 'deps\ffmpeg\include'))) {
    Write-Host 'Third-party SDKs missing, running bootstrap-deps.ps1 first...'
    & (Join-Path $PSScriptRoot 'bootstrap-deps.ps1')
}

Push-Location $root
try {
    if ($Clean -and (Test-Path build\windows)) { Remove-Item -Recurse -Force build\windows }
    cmake --preset windows @CMakeArgs
    if ($LASTEXITCODE) { throw "CMake configure failed ($LASTEXITCODE)" }
    cmake --build --preset $Config
    if ($LASTEXITCODE) { throw "Build failed ($LASTEXITCODE)" }
    if ($Test) {
        ctest --preset $Config
        if ($LASTEXITCODE) { throw "Tests failed ($LASTEXITCODE)" }
    }
    Write-Host "Binaries: $(Join-Path $root "build\windows\bin\$((Get-Culture).TextInfo.ToTitleCase($Config) -replace 'Relwithdebinfo','RelWithDebInfo')")"
} finally {
    Pop-Location
}
