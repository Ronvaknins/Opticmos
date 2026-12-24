<#
.SYNOPSIS
    Downloads the pinned third-party SDKs Opticmos builds against into ./deps.

.DESCRIPTION
    - FFmpeg 8.1.2 "full_build-shared" (GPL, includes NVENC, QSV, AMF, x264, x265, SRT)
    - Qt 6.11.3 for MSVC 2022 x64 (qtbase + qtsvg)

    Every archive is verified against a pinned SHA-256 before extraction.
    Re-running the script is cheap: already-extracted components are skipped.

.EXAMPLE
    pwsh -File scripts/bootstrap-deps.ps1
#>
[CmdletBinding()]
param(
    [string]$DepsDir,
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
# Windows PowerShell 5.1 does not populate $PSScriptRoot inside param() defaults.
if (-not $DepsDir) { $DepsDir = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) '..\deps' }
$ProgressPreference = 'SilentlyContinue'   # Invoke-WebRequest is 10x slower with the progress bar

$FFmpegVersion = '8.1.2'
$QtVersion = '6.11.3'
# Qt sometimes rebuilds a release and deletes the previous build from its server. When that
# happens, open $QtRepo in a browser, put the new build number here, and copy the SHA-256
# values that Qt publishes next to each file (add ".sha256" to the file's address).
$QtBuild = '6.11.3-0-202610220312'
$QtRepo = 'https://download.qt.io/online/qtsdkrepository/windows_x86/desktop/qt6_6113/qt6_6113_msvc2022_64/qt.qt6.6113.win64_msvc2022_64'
$QtSuffix = 'Windows-Windows_11_24H2-MSVC2022-Windows-Windows_11_24H2-X86_64.7z'

$Components = @(
    @{
        Name   = 'ffmpeg'
        Url    = "https://github.com/GyanD/codexffmpeg/releases/download/$FFmpegVersion/ffmpeg-$FFmpegVersion-full_build-shared.7z"
        Sha256 = 'cba748035c21ce1431d0823c7a3a711f38616f89f87a265dceddf9b7f6749d2d'
        Dest   = 'ffmpeg'
        Strip  = "ffmpeg-$FFmpegVersion-full_build-shared"
        Marker = 'include\libavcodec\avcodec.h'
    },
    @{
        Name   = 'qtbase'
        Url    = "$QtRepo/$($QtBuild)qtbase-$QtSuffix"
        Sha256 = '68be61b613b963daf206834fdcc57dd3b84baff3082e50679e5846ca4a7a8b86'
        Dest   = "qt\$QtVersion\msvc2022_64"
        Marker = 'lib\cmake\Qt6\Qt6Config.cmake'
    },
    @{
        Name   = 'qtsvg'
        Url    = "$QtRepo/$($QtBuild)qtsvg-$QtSuffix"
        Sha256 = 'e8c789e1a059601dd82114dd9560952891e7c8e94e1cb291166eb61d74800353'
        Dest   = "qt\$QtVersion\msvc2022_64"
        Marker = 'lib\cmake\Qt6Svg\Qt6SvgConfig.cmake'
    }
)

function Get-Archive([hashtable]$c, [string]$downloads) {
    $file = Join-Path $downloads ([IO.Path]::GetFileName($c.Url))
    if (-not (Test-Path $file)) {
        Write-Host "  downloading $($c.Url)"
        $tmp = "$file.part"
        try { Invoke-WebRequest -UseBasicParsing -Uri $c.Url -OutFile $tmp }
        catch { throw "$($c.Name): download failed ($($_.Exception.Message)). If the file is gone from the server, update the pinned version at the top of this script." }
        Move-Item -Force $tmp $file
    }
    $hash = (Get-FileHash -Algorithm SHA256 $file).Hash.ToLowerInvariant()
    if ($c.Sha256 -and $hash -ne $c.Sha256) {
        Remove-Item -Force $file
        throw "$($c.Name): SHA-256 mismatch (expected $($c.Sha256), got $hash). The download was deleted; re-run to retry."
    }
    if (-not $c.Sha256) { Write-Warning "$($c.Name): no pinned hash, downloaded SHA-256 is $hash" }
    return $file
}

function Expand-Component([hashtable]$c, [string]$archive) {
    $dest = Join-Path $DepsDir $c.Dest
    New-Item -ItemType Directory -Force $dest | Out-Null
    Write-Host "  extracting to $dest"
    $staging = Join-Path $DepsDir ".staging-$($c.Name)"
    if (Test-Path $staging) { Remove-Item -Recurse -Force $staging }
    New-Item -ItemType Directory -Force $staging | Out-Null
    # Windows 11's own tar reads .7z; the one in Windows 10 and Server 2022 does not,
    # so use 7-Zip when it is installed.
    $sevenZip = @((Get-Command 7z.exe -ErrorAction SilentlyContinue).Source, "$env:ProgramFiles\7-Zip\7z.exe") |
        Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
    if ($sevenZip) {
        & $sevenZip x $archive "-o$staging" -y -bso0 -bsp0
    } else {
        & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $staging
    }
    if ($LASTEXITCODE -ne 0) {
        throw "$($c.Name): extraction failed (exit $LASTEXITCODE). On Windows 10, install 7-Zip (https://www.7-zip.org) and re-run."
    }
    $src = if ($c.Strip) { Join-Path $staging $c.Strip } else { $staging }
    Get-ChildItem -Force $src | ForEach-Object {
        $target = Join-Path $dest $_.Name
        if ($_.PSIsContainer -and (Test-Path $target)) {
            # Merge directories (qtsvg lands inside the qtbase tree).
            & robocopy.exe $_.FullName $target /E /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "$($c.Name): robocopy failed ($LASTEXITCODE)" }
            $global:LASTEXITCODE = 0   # 1-7 mean success; CI would read them as a failure
        } else {
            Move-Item -Force $_.FullName $target
        }
    }
    Remove-Item -Recurse -Force $staging
}

New-Item -ItemType Directory -Force $DepsDir | Out-Null
$DepsDir = (Resolve-Path $DepsDir).Path
$downloads = Join-Path $DepsDir 'downloads'
New-Item -ItemType Directory -Force $downloads | Out-Null

foreach ($c in $Components) {
    $marker = Join-Path (Join-Path $DepsDir $c.Dest) $c.Marker
    if ((Test-Path $marker) -and -not $Force) {
        Write-Host "[$($c.Name)] already present"
        continue
    }
    Write-Host "[$($c.Name)]"
    $archive = Get-Archive $c $downloads
    Expand-Component $c $archive
    if (-not (Test-Path $marker)) { throw "$($c.Name): expected file missing after extraction: $marker" }
}

# Qt's CMake packages are relocatable, so nothing needs patching for CMake builds.
$qtPrefix = Join-Path $DepsDir "qt\$QtVersion\msvc2022_64"
Write-Host ''
Write-Host 'Dependencies ready:'
Write-Host "  FFMPEG_ROOT      = $(Join-Path $DepsDir 'ffmpeg')"
Write-Host "  CMAKE_PREFIX_PATH= $qtPrefix"
