# Checks the installer and the portable zip made by build_installer.ps1 before they are published.
#
# Usage (from the repository root):
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\check_release.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File installer\check_release.ps1 -Version 1.4.3 -QtRoot C:\Qt\6.10.3\msvc2022_64
#
# Portable zip: extracted to a temporary folder, then the files, the versions and the programs are
# checked. Installer: installed silently for the current user into a temporary folder, checked the
# same way, then uninstalled.
#
# The installer has the same identifier as a real installation and would replace it. So when Modbus
# Control is installed (or .mbproj files are associated with a program) that part is skipped, unless
# -AllowReplace is given; the installation is then replaced and removed.
#
# Exit code: 0 when nothing failed (a skipped part is reported), 1 otherwise.

param(
    [string]$Version = '',
    [string]$QtRoot = 'C:\Qt\6.10.3\msvc2022_64',
    [switch]$AllowReplace
)

$ErrorActionPreference = 'Stop'
$script:failures = 0

function Write-Check([bool]$Ok, [string]$Text) {
    if ($Ok) {
        Write-Host "PASS  $Text" -ForegroundColor Green
    } else {
        Write-Host "FAIL  $Text" -ForegroundColor Red
        $script:failures++
    }
}

# Runs a program; returns its exit code, or -1 when it did not end in time (it is then stopped).
function Invoke-Program([string]$File, [string]$Arguments, [string]$OutFile, [int]$Seconds = 60) {
    $p = Start-Process -FilePath $File -ArgumentList $Arguments -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput $OutFile -RedirectStandardError "$OutFile.err"
    $null = $p.Handle # keeps the exit code readable
    if (-not $p.WaitForExit($Seconds * 1000)) {
        $p.Kill()
        return -1
    }
    return $p.ExitCode
}

function Test-Folder([string]$Root, [string]$Name, [bool]$Portable) {
    $bin = Join-Path $Root 'bin'

    # The same guides, pictures and examples as in the repository.
    $missing = @()
    foreach ($set in @(@('examples', '*.mbproj'), @('examples', '*.mbloop'), @('docs', '*.md'), @('docs\fr', '*.md'),
                       @('docs\images\en', '*'), @('docs\images\fr', '*'))) {
        foreach ($f in Get-ChildItem -Path (Join-Path $repo $set[0]) -Filter $set[1] -File) {
            $copy = Join-Path $Root (Join-Path $set[0] $f.Name)
            if (-not (Test-Path -LiteralPath $copy) -or
                (Get-FileHash -LiteralPath $copy).Hash -ne (Get-FileHash -LiteralPath $f.FullName).Hash) {
                $missing += Join-Path $set[0] $f.Name
            }
        }
    }
    Write-Check ($missing.Count -eq 0) "${Name}: guides, pictures and examples are up to date $($missing -join ', ')"
    Write-Check (@(Get-ChildItem -Path (Join-Path $Root 'licenses') -File -ErrorAction SilentlyContinue).Count -gt 0) "${Name}: licence texts"
    Write-Check ((Test-Path (Join-Path $bin 'portable.txt')) -eq $Portable) "${Name}: portable marker is $(if ($Portable) { 'present' } else { 'absent' })"
    Write-Check (-not (Test-Path (Join-Path $bin 'settings'))) "${Name}: no settings of an earlier run"

    foreach ($exe in 'modbus_control.exe', 'modbus_loop_sim.exe', 'modbus_test_server.exe') {
        # The programs have no version resource: look for the version text they were compiled with.
        $path = Join-Path $bin $exe
        $found = $false
        if (Test-Path $path) {
            $bytes = [System.IO.File]::ReadAllBytes($path)
            $found = [System.Text.Encoding]::ASCII.GetString($bytes).Contains($Version) -or
                     [System.Text.Encoding]::Unicode.GetString($bytes).Contains($Version) -or
                     [System.Text.Encoding]::Unicode.GetString($bytes, 1, $bytes.Length - 1).Contains($Version)
        }
        Write-Check $found "${Name}: $exe is version $Version"
    }

    # Only the programs' own DLLs may be used, so Qt and vcpkg must not be on PATH.
    $out = Join-Path $work "$Name.txt"
    $savedPath = $env:PATH
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    try {
        $code = Invoke-Program (Join-Path $bin 'modbus_test_server.exe') '--version' $out
        $text = Get-Content -Raw -LiteralPath $out
        Write-Check ($code -eq 0 -and "$text" -match [regex]::Escape($Version)) "${Name}: the test server starts"

        # Windowless runs need Qt's offscreen plugin, which the packages do not contain.
        $plugins = Join-Path $QtRoot 'plugins\platforms'
        if (Test-Path (Join-Path $plugins 'qoffscreen.dll')) {
            $env:QT_QPA_PLATFORM = 'offscreen'
            $env:QT_QPA_PLATFORM_PLUGIN_PATH = $plugins
            $project = Join-Path $Root 'examples\loop101.mbproj'
            $code = Invoke-Program (Join-Path $bin 'modbus_control.exe') "--smoke `"$project`"" $out
            Write-Check ($code -eq 0) "${Name}: Modbus Control starts and opens a project (exit code $code)"
            $code = Invoke-Program (Join-Path $bin 'modbus_loop_sim.exe') '--headless --help' $out
            Write-Check ($code -eq 0) "${Name}: the loop simulator starts (exit code $code)"
            if ($Portable) {
                Write-Check (Test-Path (Join-Path $bin 'settings')) "${Name}: settings are kept next to the programs"
            }
        } else {
            Write-Check $false "${Name}: qoffscreen.dll not found in $plugins (give -QtRoot): the programs were not started"
        }
    } finally {
        $env:PATH = $savedPath
        $env:QT_QPA_PLATFORM = $null
        $env:QT_QPA_PLATFORM_PLUGIN_PATH = $null
    }
}

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if ([string]::IsNullOrEmpty($Version)) {
    $m = [regex]::Match((Get-Content -Raw -Path (Join-Path $repo 'CMakeLists.txt')), 'project\(\s*ModbusControl\s+VERSION\s+(\d+\.\d+\.\d+)')
    if (-not $m.Success) { Write-Host 'ERROR: no version in CMakeLists.txt' -ForegroundColor Red; exit 1 }
    $Version = $m.Groups[1].Value
}
$zip = Join-Path $repo "out\installer\ModbusControl-$Version-portable.zip"
$setup = Join-Path $repo "out\installer\ModbusControl-$Version-setup.exe"
$work = Join-Path ([System.IO.Path]::GetTempPath()) ("mc_release_" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null

try {
    # ---- Portable zip ----
    if (Test-Path $zip) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [System.IO.Compression.ZipFile]::OpenRead($zip)
        $bad = @($archive.Entries | Where-Object { $_.FullName -notlike "ModbusControl-$Version/*" -or $_.FullName.Contains('\') })
        $archive.Dispose()
        Write-Check ($bad.Count -eq 0) 'portable: one top folder, forward slashes'
        [System.IO.Compression.ZipFile]::ExtractToDirectory($zip, (Join-Path $work 'portable'))
        Test-Folder (Join-Path $work "portable\ModbusControl-$Version") 'portable' $true
    } else {
        Write-Check $false "portable: $zip not found"
    }

    # ---- Installer ----
    $key = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{39296A81-3C82-44F9-B595-3D52E9171D44}_is1'
    $installed = (Test-Path "HKCU:\$key") -or (Test-Path "HKLM:\$key") -or (Test-Path 'HKCU:\Software\Classes\.mbproj')
    if (-not (Test-Path $setup)) {
        Write-Check $false "installer: $setup not found"
    } elseif ($installed -and -not $AllowReplace) {
        Write-Host 'SKIP  installer: Modbus Control is installed on this computer and would be replaced (-AllowReplace)' -ForegroundColor Yellow
    } else {
        $target = Join-Path $work 'installed'
        $code = Invoke-Program $setup "/VERYSILENT /SUPPRESSMSGBOXES /CURRENTUSER /NOICONS /NORESTART /DIR=`"$target`"" (Join-Path $work 'setup.txt') 300
        Write-Check ($code -eq 0) "installer: silent installation (exit code $code)"
        $uninstaller = Join-Path $target 'unins000.exe'
        if (Test-Path $uninstaller) {
            try {
                Test-Folder $target 'installer' $false
            } finally {
                $code = Invoke-Program $uninstaller '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' (Join-Path $work 'uninstall.txt') 120
                # The uninstaller goes on in a copy of itself after the first process has ended.
                for ($i = 0; $i -lt 60 -and (Test-Path $uninstaller); $i++) { Start-Sleep -Milliseconds 500 }
                Write-Check ($code -eq 0 -and -not (Test-Path (Join-Path $target 'bin'))) 'installer: silent uninstallation removes the programs'
                Write-Check (-not (Test-Path "HKCU:\$key")) 'installer: no longer listed in the installed apps'
            }
        }
    }
} finally {
    Remove-Item -Recurse -Force -LiteralPath $work -ErrorAction SilentlyContinue
}

Write-Host ''
if ($script:failures -gt 0) {
    Write-Host "$($script:failures) check(s) failed for version $Version." -ForegroundColor Red
    exit 1
}
Write-Host "Version ${Version}: all checks passed." -ForegroundColor Green
exit 0
