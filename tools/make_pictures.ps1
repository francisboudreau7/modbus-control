# Regenerates the pictures of the documentation in docs\images\en and docs\images\fr, and the
# animated demo (demo.gif) of each language. See tools\doc_pictures\README.md.
#
# Usage (from the repository root):
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_pictures.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_pictures.ps1 -Preset msvc-debug
#
# Needs what a normal build needs (VCPKG_ROOT set) and Python with Pillow.

param(
    [ValidateSet('msvc-release', 'msvc-debug')]
    [string]$Preset = 'msvc-release'
)

$ErrorActionPreference = 'Stop'

function Fail([string]$Message) {
    Write-Host "ERROR: $Message" -ForegroundColor Red
    exit 1
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$buildDir = Join-Path $repo "build\$Preset"

# The MSVC environment, unless this shell already has it.
$enter = ''
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { Fail 'Run this from a "x64 Native Tools" prompt (vswhere.exe not found).' }
    $vsPath = & $vswhere -latest -version '[17,)' -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) { Fail 'Visual Studio 2022 (or its Build Tools) with the C++ workload is needed.' }
    $enter = "`"$vsPath\VC\Auxiliary\Build\vcvars64.bat`" >nul && "
}

Push-Location $repo
try {
    # The option is switched off again afterwards: ordinary builds of this folder skip the tool.
    cmd /c "${enter}cmake --preset $Preset -DMC_BUILD_DOC_PICTURES=ON && cmake --build --preset $Preset --target mc_doc_pictures"
    $built = $LASTEXITCODE
    $tool = Join-Path $buildDir 'bin\mc_doc_pictures.exe'
    if ($built -ne 0 -or -not (Test-Path $tool)) { Fail 'The build failed.' }

    foreach ($lang in 'en', 'fr') {
        $images = Join-Path $repo "docs\images\$lang"
        $frames = Join-Path $buildDir "doc_frames\$lang"
        if (Test-Path $frames) { Remove-Item -Recurse -Force $frames }

        & $tool --out $images --lang $lang
        if ($LASTEXITCODE -ne 0) { Fail "The pictures ($lang) failed." }
        & $tool --frames $frames --lang $lang
        if ($LASTEXITCODE -ne 0) { Fail "The frames ($lang) failed." }
        & python (Join-Path $PSScriptRoot 'make_demo.py') $frames (Join-Path $images 'demo.gif')
        if ($LASTEXITCODE -ne 0) { Fail "The animation ($lang) failed." }
    }

    cmd /c "${enter}cmake --preset $Preset -DMC_BUILD_DOC_PICTURES=OFF" | Out-Null
} finally {
    Pop-Location
}
Write-Host 'Pictures written to docs\images\en and docs\images\fr.'
