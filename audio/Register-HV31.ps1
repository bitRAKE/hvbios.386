#Requires -RunAsAdministrator
[CmdletBinding(SupportsShouldProcess)]
param([switch]$Remove)
$ErrorActionPreference = 'Stop'
$name = 'HV31HOST PCM v1'
$parent = 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Virtualization\GuestCommunicationServices'
$key = Join-Path $parent '31445541-facb-11e6-bd58-64006a7986d3'
if (-not [Environment]::Is64BitProcess) { throw 'Use 64-bit PowerShell' }
if (Test-Path -LiteralPath $key) {
    $entry = Get-Item -LiteralPath $key
    if ($entry.GetValue('ElementName') -ne $name) { throw 'Service GUID already owned by another registration' }
    if ($Remove) {
        if ($entry.SubKeyCount -or $entry.ValueCount -ne 1) { throw 'Unexpected service properties' }
        if ($PSCmdlet.ShouldProcess($key,'Unregister HV31HOST')) {
            Remove-Item -LiteralPath $key
        }
    } else { Write-Output 'HV31HOST already registered' }
} elseif (-not $Remove) {
    if ($PSCmdlet.ShouldProcess($key,'Register HV31HOST')) {
        $null = New-Item -Path $key
        $null = New-ItemProperty -LiteralPath $key -Name ElementName -PropertyType String -Value $name
    }
}
