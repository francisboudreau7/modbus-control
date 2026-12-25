# Builds Modbus Control and the Windows installer (Inno Setup 6), then the portable zip.
#
# Usage (from the repository root):
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\build_installer.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\build_installer.ps1 -Preset msvc-debug -Version 0.1.1
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\build_installer.ps1 -SkipBuild
#
# Output:
#   out\build      CMake build tree
#   out\install    installed runnable folder (cmake --install)
#   out\installer  ModbusControl-<version>-setup.exe and ModbusControl-<version>-portable.zip
#   out\portable   staging folder of the portable zip (ModbusControl-<version>\)
#
# -SkipBuild skips the CMake configure, build and install and the ISCC step. It only builds the
# portable zip from the existing out\install folder.

param(
    [string]$Preset = 'msvc-release',
    [string]$Version = '',
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'

function Fail([string]$Message) {
    Write-Host "ERROR: $Message" -ForegroundColor Red
    exit 1
}

# Copies the files matching $Filter (not recursive) from $SourceDir into $DestDir.
function Copy-Extra([string]$SourceDir, [string]$Filter, [string]$DestDir) {
    $files = @(Get-ChildItem -LiteralPath $SourceDir -Filter $Filter -File)
    if ($files.Count -eq 0) { Fail "No $Filter files in $SourceDir" }
    New-Item -ItemType Directory -Force -Path $DestDir | Out-Null
    $files | Copy-Item -Destination $DestDir -Force
}

# Paths
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$out = Join-Path $repo 'out'
$buildDir = Join-Path $out 'build'
$installDir = Join-Path $out 'install'
$installerDir = Join-Path $out 'installer'
$portableRoot = Join-Path $out 'portable'
$issFile = Join-Path $PSScriptRoot 'modbus_control.iss'
$portableMarker = Join-Path $PSScriptRoot 'portable.txt'

if (-not (Test-Path (Join-Path $repo 'CMakeLists.txt'))) { Fail "CMakeLists.txt not found in $repo" }
if (-not (Test-Path $issFile)) { Fail "Inno Setup script not found: $issFile" }
if (-not (Test-Path $portableMarker)) { Fail "Portable marker not found: $portableMarker" }

# Version from the project() call
if ([string]::IsNullOrEmpty($Version)) {
    $cmakeText = Get-Content -Raw -Path (Join-Path $repo 'CMakeLists.txt')
    $m = [regex]::Match($cmakeText, 'project\(\s*ModbusControl\s+VERSION\s+(\d+\.\d+\.\d+)')
    if (-not $m.Success) { Fail 'Could not read the version from project(ModbusControl VERSION x.y.z) in CMakeLists.txt' }
    $Version = $m.Groups[1].Value
}
Write-Host "Preset:  $Preset"
Write-Host "Version: $Version"

if ($SkipBuild) {
    Write-Host 'Skipping the build and the installer (-SkipBuild): using the existing install folder.'
    if (-not (Test-Path (Join-Path $installDir 'bin\modbus_control.exe'))) {
        Fail "-SkipBuild needs an existing install, but bin\modbus_control.exe is missing under $installDir. Run the script without -SkipBuild first."
    }
} else {
    # Locate vcvars64.bat (vswhere first, then the VS 2022 Build Tools default path)
    $vcvars = $null
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vsPath) {
            $candidate = Join-Path $vsPath 'VC\Auxiliary\Build\vcvars64.bat'
            if (Test-Path $candidate) { $vcvars = $candidate }
        }
    }
    if (-not $vcvars) {
        $candidate = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
        if (Test-Path $candidate) { $vcvars = $candidate }
    }
    if (-not $vcvars) { Fail 'vcvars64.bat not found. Install Visual Studio 2022 Build Tools with the C++ workload.' }
    Write-Host "vcvars:  $vcvars"

    # Configure, build and install inside a cmd session with the MSVC environment.
    # A generated .cmd file avoids PowerShell quoting problems with cmd /c.
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $batch = Join-Path $out 'build_installer_env.cmd'
    $lines = @(
        '@echo off',
        "call `"$vcvars`" >nul",
        'if errorlevel 1 exit /b 10',
        "cmake --preset $Preset -B `"$buildDir`"",
        'if errorlevel 1 exit /b 11',
        "cmake --build `"$buildDir`"",
        'if errorlevel 1 exit /b 12',
        "cmake --install `"$buildDir`" --prefix `"$installDir`"",
        'if errorlevel 1 exit /b 13'
    )
    Set-Content -Path $batch -Value $lines -Encoding Ascii

    Write-Host 'Configuring, building and installing (the first configure takes several minutes)...'
    & cmd.exe /c "`"$batch`""
    if ($LASTEXITCODE -ne 0) {
        $step = @{ 10 = 'loading vcvars64'; 11 = 'configuring'; 12 = 'building'; 13 = 'installing' }[$LASTEXITCODE]
        if (-not $step) { $step = 'building' }
        Fail "CMake failed while $step (exit code $LASTEXITCODE)."
    }

    if (-not (Test-Path (Join-Path $installDir 'bin\modbus_control.exe'))) {
        Fail "Install step finished but bin\modbus_control.exe is missing under $installDir"
    }

    # Locate ISCC.exe
    $iscc = $null
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
    if (-not $iscc) {
        $candidate = Join-Path $env:LOCALAPPDATA 'Programs\Inno Setup 6\ISCC.exe'
        if (Test-Path $candidate) { $iscc = $candidate }
    }
    if (-not $iscc) {
        $candidate = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'
        if (Test-Path $candidate) { $iscc = $candidate }
    }
    if (-not $iscc) { Fail 'ISCC.exe (Inno Setup 6) not found. Install it from https://jrsoftware.org/isinfo.php' }
    Write-Host "ISCC:    $iscc"

    # Compile the installer
    New-Item -ItemType Directory -Force -Path $installerDir | Out-Null
    $setupExe = Join-Path $installerDir "ModbusControl-$Version-setup.exe"
    if (Test-Path $setupExe) { Remove-Item -Force $setupExe }

    & $iscc "/DAppVersion=$Version" "/DSourceDir=$installDir" "/DRepoDir=$repo" "/O$installerDir" $issFile
    if ($LASTEXITCODE -ne 0) { Fail "ISCC failed (exit code $LASTEXITCODE)." }
    if (-not (Test-Path $setupExe)) { Fail "ISCC succeeded but $setupExe was not created." }

    $sizeMB = [math]::Round((Get-Item $setupExe).Length / 1MB, 2)
    Write-Host ''
    Write-Host "Installer created: $setupExe ($sizeMB MB)" -ForegroundColor Green
}

# Portable zip: a copy of the install folder with the extra files the installer adds, plus the
# portable.txt marker that makes the programs keep their settings in bin\settings.
Write-Host ''
Write-Host 'Building the portable zip...'
$portableStage = Join-Path $portableRoot "ModbusControl-$Version"
if (Test-Path $portableRoot) { Remove-Item -Recurse -Force $portableRoot }
New-Item -ItemType Directory -Force -Path $portableStage | Out-Null
Get-ChildItem -LiteralPath $installDir | Copy-Item -Destination $portableStage -Recurse -Force

Copy-Extra (Join-Path $repo 'examples') '*.mbproj' (Join-Path $portableStage 'examples')
Copy-Extra (Join-Path $repo 'examples') '*.mbloop' (Join-Path $portableStage 'examples')
Copy-Extra (Join-Path $repo 'docs') '*.md' (Join-Path $portableStage 'docs')
Copy-Extra (Join-Path $repo 'docs\fr') '*.md' (Join-Path $portableStage 'docs\fr')
Copy-Item -LiteralPath (Join-Path $repo 'docs\images') -Destination (Join-Path $portableStage 'docs') -Recurse -Force
Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $portableStage -Force
Copy-Item -LiteralPath $portableMarker -Destination (Join-Path $portableStage 'bin\portable.txt') -Force

# Settings saved by a previous run must not go into the zip.
$settingsDir = Join-Path $portableStage 'bin\settings'
if (Test-Path $settingsDir) { Remove-Item -Recurse -Force $settingsDir }

$zipPath = Join-Path $installerDir "ModbusControl-$Version-portable.zip"
New-Item -ItemType Directory -Force -Path $installerDir | Out-Null
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
# Entries are written one by one with forward slashes: Compress-Archive in Windows PowerShell 5.1
# stores backslashes, which some unzip tools don't treat as folders.
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$stageParent = (Resolve-Path $portableRoot).Path.TrimEnd('\') + '\'
$zip = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    Get-ChildItem -LiteralPath $portableStage -Recurse -File | ForEach-Object {
        $entryName = $_.FullName.Substring($stageParent.Length).Replace('\', '/')
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
            $zip, $_.FullName, $entryName, [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
} finally {
    $zip.Dispose()
}
if (-not (Test-Path $zipPath)) { Fail "The portable zip was not created: $zipPath" }

$zipMB = [math]::Round((Get-Item $zipPath).Length / 1MB, 2)
Write-Host "Portable zip created: $zipPath ($zipMB MB)" -ForegroundColor Green
exit 0
