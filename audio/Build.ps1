[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FasmgRoot,
    [Parameter(Mandatory)][string]$Destination,
    [switch]$Automatic
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $FasmgRoot).Path
$src = Split-Path -Parent $PSScriptRoot
$assembler = Join-Path $root 'core\fasmg.exe'
$dest = (New-Item -ItemType Directory -Path $Destination -Force).FullName
if ($dest -eq "$src\vxd") { throw 'Build into a separate output directory' }
$original = $env:INCLUDE
function Build-Module([string]$Source, [string]$Name, [string[]]$Options) {
    $path = Join-Path $src $Source
    $target = Join-Path $dest $Name
    & $assembler @Options $path $target
    if ($LASTEXITCODE -ne 0) { throw "Assembly failed for $Source" }
}
try {
    $env:INCLUDE = "$root\packages\x86\include;$src\dev\include;$src\vxd"
    $test = @()
    if ($Automatic) { $test = @('-i','AUTOMATIC=1') }
    Build-Module 'audio\hv31host.asm' 'HV31HOST.EXE' @()
    Build-Module 'vxd\hyperv.asm' 'HYPERV.386' @('-i','HVSOCK=1')
    Build-Module 'vxd\hvdos.asm' 'HVDOS.COM' @('-i','HVSOCK=1')
    Build-Module 'audio\hvwave.asm' 'HVWAVE.DRV' @()
    Build-Module 'audio\hwwtest.asm' 'HWWTEST.EXE' @()
    Build-Module 'audio\hvplay.asm' 'HVPLAY.EXE' $test
    Build-Module 'audio\hvplay.asm' 'HVPLAY.COM' (@('-i','DOS_PLAYER=1') + $test)
    Copy-Item -LiteralPath "$PSScriptRoot\Register-HV31.ps1" -Destination $dest
} finally {
    $env:INCLUDE = $original
}
