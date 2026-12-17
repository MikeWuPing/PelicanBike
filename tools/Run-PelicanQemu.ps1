param(
  [string]$ProjectRoot = 'D:\Work\Code\PelicanBike',
  [switch]$Interactive,
  [string]$OvmfCode = '',
  [int]$QmpPort = 4571,
  [string]$Script = '',
  [int]$MaxShots = 200,
  [string]$StopWhenSerial = '',
  [string]$ExpectSerial = 'PELICANREADY',
  [string]$QemuExtra = '',
  [string]$Accel = 'whpx',
  [string]$Display = 'none',
  [int]$MemoryMb = 1024
)
$ErrorActionPreference = 'Stop'
# PS 5.1 Start-Process throws on case-duplicate env keys (HTTPS_PROXY vs https_proxy).
# QEMU needs no proxy; clear them for this process so launching is deterministic.
foreach ($pn in @('http_proxy','https_proxy','all_proxy','no_proxy')) {
  [Environment]::SetEnvironmentVariable($pn, $null, 'Process')
}
$qemu = 'C:\Program Files\qemu\qemu-system-x86_64.exe'
$runLogs = Join-Path $ProjectRoot 'run_logs'
$snapshot = Join-Path $ProjectRoot 'snapshot'
New-Item -ItemType Directory -Force -Path $runLogs, $snapshot | Out-Null
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$serial = Join-Path $runLogs ($stamp + '_serial.log')
$stderrLog = Join-Path $runLogs ($stamp + '_stderr.log')
$stdoutLog = Join-Path $runLogs ($stamp + '_stdout.log')
$diskDir = Join-Path $ProjectRoot 'qemu_disk'
$diskImg = Join-Path $ProjectRoot 'qemu_disk.img'
if ($OvmfCode -eq '') { $OvmfCode = Join-Path $ProjectRoot 'firmware\OVMF_CODE.fd' }

# Fail-closed gate: staged efi + expected must exist and be self-consistent.
$stagedEfi = Join-Path $diskDir 'pelicanbike.efi'
$stagedExpected = Join-Path $diskDir 'expected_version.txt'
if (!(Test-Path $stagedEfi)) { throw "$stagedEfi not found; run tools/Build-Pelican.ps1 first" }
if (!(Test-Path $stagedExpected)) { throw "$stagedExpected not found; run tools/Build-Pelican.ps1 first" }

$tempImage = Join-Path $env:TEMP ("pelican_disk_$stamp.img")
Copy-Item $diskImg $tempImage -Force

$displayArg = if ($Interactive) { "-display sdl" } else { "-display $Display" }
$accelArg = if ($Accel -ne '') { "-accel $Accel" } else { "" }
$qemuArgs = "-m ${MemoryMb}M -vga std -net none $accelArg $QemuExtra $displayArg -serial file:`"$serial`" -qmp tcp:127.0.0.1:$QmpPort,server,nowait -drive if=pflash,format=raw,readonly=on,file=`"$OvmfCode`" -drive format=raw,file=`"$tempImage`",cache=directsync"
$proc = $null
$py = Join-Path $ProjectRoot 'tools\qmp_drive.py'
try {
  $proc = Start-Process -FilePath $qemu -ArgumentList $qemuArgs -PassThru `
    -RedirectStandardError $stderrLog -RedirectStandardOutput $stdoutLog
  if ($Interactive) {
    $proc.WaitForExit()
  } else {
    $qmpArgs = @($py, '--port', $QmpPort, '--shot-dir', $snapshot, '--qemu-pid', $proc.Id, '--max-shots', $MaxShots)
    if ($Script) {
      $scriptContent = Get-Content -Raw $Script
      $qmpArgs += @('--script', $scriptContent, '--serial-log', $serial)
    }
    if ($StopWhenSerial) {
      $qmpArgs += @('--until-file', $serial, '--until-text', $StopWhenSerial)
    }
    $prevEAP = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
      python @qmpArgs
      $pyExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = $prevEAP }
    if ($pyExit -ne 0) { throw "qmp_drive failed (exit $pyExit)" }
  }
} finally {
  if ($proc -ne $null -and -not $proc.HasExited) {
    try { $proc.Kill(); $proc.WaitForExit() } catch {}
  }
}
$err = if (Test-Path $stderrLog) { Get-Content -Raw $stderrLog } else { '' }
if ($err -match 'assertion|Assertion failed|ERROR:') {
  Write-Host 'QEMU STDERR:'
  Write-Host $err
  throw "QEMU reported failures (see $stderrLog)"
}
if ($Interactive) {
  Write-Host "SERIAL: $serial"
  Write-Host "DISK: $tempImage (kept for host-side inspect)"
  exit 0
}
$checkArgs = @{
  ExpectedVersionFile = $stagedExpected
  SerialLog = $serial
  SnapshotDir = $snapshot
}
if ($ExpectSerial) { $checkArgs.ExpectSerial = $ExpectSerial }
& (Join-Path $ProjectRoot 'tools\Check-Version.ps1') @checkArgs
Write-Host "SERIAL: $serial"
Write-Host "SNAPSHOT: $snapshot"
Write-Host "DISK: $tempImage (kept for host-side inspect)"
