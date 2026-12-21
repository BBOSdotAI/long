# Installs WSL2 Ubuntu 24.04 and writes %UserProfile%\.wslconfig for the Rattle bootstrap.
# Run from an elevated PowerShell started by the same Windows user who will use WSL
# (elevating as a different admin account writes .wslconfig and the distro to that account).
# A reboot is usually required after the first install. Stops all running WSL VMs (incl. Docker Desktop).
#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'

$distro = 'Ubuntu-24.04'
$wslConfig = Join-Path $env:UserProfile '.wslconfig'

function Invoke-Wsl {
    & wsl.exe @args
    if ($LASTEXITCODE -ne 0) { throw "wsl.exe $args failed with exit code $LASTEXITCODE" }
}

# VirtualizationFirmwareEnabled reads False whenever a hypervisor is already running, so trust HypervisorPresent.
$cs = Get-CimInstance Win32_ComputerSystem
$cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
if (-not $cs.HypervisorPresent -and -not $cpu.VirtualizationFirmwareEnabled) {
    throw 'CPU virtualization is off. Enable Intel VT-x in BIOS, then rerun.'
}
Write-Host ("User: {0}, RAM: {1:N1} GiB, logical CPUs: {2}" -f $env:USERNAME, ($cs.TotalPhysicalMemory / 1GB), $cpu.NumberOfLogicalProcessors)

# Bootstrap wants 32 GiB; host has ~31.8. Leave Windows headroom and let swap absorb the peak.
# Fewer processors lowers peak memory of the parallel stages.
$desired = @"
[wsl2]
memory=26GB
swap=32GB
processors=12
networkingMode=mirrored
"@

if (Test-Path $wslConfig) {
    $current = Get-Content $wslConfig -Raw
    if ("$current".Trim() -ne $desired.Trim()) {
        $backup = "$wslConfig.bak-$(Get-Date -Format yyyyMMddHHmmss)"
        Copy-Item $wslConfig $backup
        Write-Warning "Replacing existing .wslconfig. Other settings in it (networking, Docker...) are NOT kept; restore them from $backup if needed."
    }
}
Set-Content -Path $wslConfig -Value $desired -Encoding ascii
Write-Host "Wrote $wslConfig"

# Registry lookup instead of 'wsl -l': on a host without WSL the wsl.exe stub may prompt and auto-install.
$lxss = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Lxss'
$installed = [bool](Get-ChildItem $lxss -ErrorAction SilentlyContinue |
    Where-Object { (Get-ItemProperty $_.PSPath).DistributionName -eq $distro })

if ($installed) {
    Write-Host "$distro already installed."
} else {
    Invoke-Wsl --install -d $distro --no-launch
    Write-Host "Installed $distro. Reboot if prompted, then run '$distro' once to create your Linux user."
}

# A WSL VM that is already running ignores the new .wslconfig until shut down.
if (Get-Command wsl.exe -ErrorAction SilentlyContinue) {
    try { Invoke-Wsl --shutdown } catch { Write-Warning "wsl --shutdown failed (expected before reboot): $_" }
}

Write-Host 'Next, inside WSL (in ~, not /mnt/d): copy scripts/build-rattle.sh to ~ and run it inside tmux.'
