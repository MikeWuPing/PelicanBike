param(
  [string]$ProjectRoot = 'D:\Work\Code\PelicanBike',
  [string]$Edk2 = 'D:\Work\Code\edk2',
  [string]$Target = 'DEBUG'
)
$ErrorActionPreference = 'Stop'
$tools = Join-Path $ProjectRoot 'tools'
$versionHeader = Join-Path $ProjectRoot 'PelicanBikePkg\Application\PelicanBike\Version.h'
$expected = Join-Path $ProjectRoot 'qemu_disk\expected_version.txt'

# Regenerate the C display lists from the SVG reference (pure Python, no deps).
python (Join-Path $tools 'gen_art.py')
if ($LASTEXITCODE -ne 0) { throw "gen_art.py failed (exit $LASTEXITCODE)" }

# PACKAGES_PATH: project root first (PelicanBikePkg), then edk2.
# .\edksetup.bat: NoDefaultCurrentDirectoryInExePath=1 on this machine.
$buildCmdPrefix = "set PACKAGES_PATH=$ProjectRoot;$Edk2&& .\edksetup.bat&& build -p PelicanBikePkg/PelicanBikePkg.dsc -a X64 -t VS2019 -b $Target"
$modOut = Join-Path $Edk2 "Build\PelicanBikePkg\${Target}_VS2019\X64\PelicanBikePkg\Application\PelicanBike"
$efi = Join-Path $Edk2 "Build\PelicanBikePkg\${Target}_VS2019\X64\PelicanBike.efi"

# qemu_disk/ is gitignored and regenerated deterministically here.
$disk = Join-Path $ProjectRoot 'qemu_disk'
if (Test-Path $disk) { Remove-Item $disk -Recurse -Force }
New-Item -ItemType Directory -Force -Path "$disk\EFI\BOOT" | Out-Null
$shellEfi = Join-Path $ProjectRoot 'firmware\Shell.efi'
if (!(Test-Path $shellEfi)) { $shellEfi = Join-Path $Edk2 'Build\EmulatorX64\DEBUG_VS2019\X64\Shell.efi' }
if (!(Test-Path $shellEfi)) { throw "Shell.efi not found in firmware\ or $Edk2\Build\EmulatorX64\DEBUG_VS2019\X64\ (build EmulatorPkg first)" }
Copy-Item $shellEfi "$disk\EFI\BOOT\BOOTX64.EFI"
Set-Content -Path (Join-Path $disk 'startup.nsh') -Value "pelicanbike.efi`n"

# Fail-closed: wipe staged efi + expected BEFORE compile.
foreach ($staged in @((Join-Path $disk 'pelicanbike.efi'), $expected)) {
  if (Test-Path $staged) { Remove-Item $staged -Force }
}
$runLogs = Join-Path $ProjectRoot 'run_logs'
New-Item -ItemType Directory -Force -Path $runLogs | Out-Null

# Version.h changes every build; nuke module output so it always recompiles.
if (Test-Path $modOut) { Remove-Item $modOut -Recurse -Force }
$buildLog = Join-Path $runLogs ((Get-Date -Format 'yyyyMMdd_HHmmss') + '_build.log')
$buaArgs = @{
  ProjectRoot         = $ProjectRoot
  Edk2Workspace       = $Edk2
  BuildCommand        = $buildCmdPrefix
  OutputHeader        = $versionHeader
  ExpectedVersionFile = $expected
  LogFile             = $buildLog
}
$v = & (Join-Path $tools 'Build-UefiApp.ps1') @buaArgs
if (!(Test-Path $efi)) { throw "built efi not found: $efi" }
Copy-Item $efi (Join-Path $disk 'pelicanbike.efi') -Force
$dist = Join-Path $ProjectRoot 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
Copy-Item $efi (Join-Path $dist 'PelicanBike.efi') -Force
python (Join-Path $tools 'mkfatimg.py') create $disk (Join-Path $ProjectRoot 'qemu_disk.img')
if ($LASTEXITCODE -ne 0) { throw "mkfatimg create failed (exit $LASTEXITCODE)" }
Write-Host "BUILT: $($v.VersionString)"
Write-Host "EFI: $efi"
Write-Host "DIST: $dist\PelicanBike.efi"
Write-Host "DISK IMG: $ProjectRoot\qemu_disk.img"
