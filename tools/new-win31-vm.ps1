<#
.SYNOPSIS
  Creates a Hyper-V generation 1 VM that suits Windows 3.1x. Run it in an elevated PowerShell.
.EXAMPLE
  .\new-win31-vm.ps1 -Disk C:\vm\win31.vhd -NewDiskMB 200 -Floppy C:\vm\dos-disk1.vfd      # install from your own disks
.EXAMPLE
  .\new-win31-vm.ps1 -Disk C:\vm\win31.vhd                                                 # use an existing disk
.NOTES
  Never changes an existing VM and never overwrites a disk. Change floppies later with
  Set-VMFloppyDiskDrive -VMName 'Windows 3.1' -Path C:\vm\disk2.vfd
#>
#Requires -RunAsAdministrator
#Requires -Modules Hyper-V
param(
    [Parameter(Mandatory)][string]$Disk,
    [int]$NewDiskMB = 0,
    [string]$Floppy = '',
    [string]$Name = 'Windows 3.1',
    [int]$MemoryMB = 32
)
$ErrorActionPreference = 'Stop'
if (Get-VM -Name $Name -ErrorAction SilentlyContinue) { throw "A VM called '$Name' already exists. Pick another -Name." }
$Disk = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Disk)
if ($Floppy) { $Floppy = (Resolve-Path -LiteralPath $Floppy).ProviderPath }
if ($NewDiskMB) {
    if (Test-Path -LiteralPath $Disk) { throw "$Disk already exists. Leave out -NewDiskMB to use it." }
    [void](New-VHD -Path $Disk -Fixed -SizeBytes ($NewDiskMB * 1MB))
} elseif (-not (Test-Path -LiteralPath $Disk)) { throw "$Disk not found. Add -NewDiskMB to create it." }

$vm = New-VM -Name $Name -Generation 1 -MemoryStartupBytes ($MemoryMB * 1MB) -VHDPath $Disk
Set-VM $vm -StaticMemory -ProcessorCount 1 -CheckpointType Disabled -AutomaticStartAction Nothing -AutomaticStopAction TurnOff
Set-VMProcessor $vm -CompatibilityForOlderOperatingSystemsEnabled $true
Get-VMNetworkAdapter $vm | Remove-VMNetworkAdapter          # Windows 3.1x has no driver for Hyper-V's adapters
if ($Floppy) {
    Set-VMFloppyDiskDrive -VMName $Name -Path $Floppy
    Set-VMBios -VMName $Name -StartupOrder Floppy, IDE, CD, LegacyNetworkAdapter
} else {
    Set-VMBios -VMName $Name -StartupOrder IDE, Floppy, CD, LegacyNetworkAdapter
}
Start-VM $vm
Start-Process vmconnect.exe -ArgumentList 'localhost', "`"$Name`""
