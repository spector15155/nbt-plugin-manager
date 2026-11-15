[CmdletBinding()]
param([string]$Sdk = 'C:\QNX650', [switch]$LabBuild)
$ErrorActionPreference = 'Stop'
$saved = @{}
foreach ($key in 'QNX_HOST','QNX_TARGET','QNX_CONFIGURATION','PATH') { $saved[$key] = [Environment]::GetEnvironmentVariable($key,'Process') }
Push-Location $PSScriptRoot
try {
    $env:QNX_HOST = (Join-Path $Sdk 'host/win32/x86').Replace('\','/')
    $env:QNX_TARGET = (Join-Path $Sdk 'target/qnx6').Replace('\','/')
    if (-not $env:QNX_CONFIGURATION) { $env:QNX_CONFIGURATION = [Environment]::GetEnvironmentVariable('QNX_CONFIGURATION','User') }
    if (-not $env:QNX_CONFIGURATION) { $env:QNX_CONFIGURATION = [Environment]::GetEnvironmentVariable('QNX_CONFIGURATION','Machine') }
    $env:PATH = "$env:QNX_HOST/usr/bin;$env:PATH"
    New-Item -ItemType Directory -Path build -Force | Out-Null
    $outputs = @('build/nbtpm-inspect')
    if ($LabBuild) {
        & python tools/resources.py
        if ($LASTEXITCODE -ne 0) { throw 'Resource build failed' }
        $outputs += @('build/lab/nbtpm','build/lab/NpmManager/libNpmManager.so','build/lab/nbtpm-boot-guard','build/lab/nbtpm-recovery-probe')
    }
    & "$env:QNX_HOST/usr/bin/make.exe" @outputs
    if ($LASTEXITCODE -ne 0) { throw 'QNX build failed' }
    foreach ($file in $outputs) {
        $bytes = [IO.File]::ReadAllBytes((Join-Path $PSScriptRoot $file))
        $kind = if ($file.EndsWith('.so')) { 3 } else { 2 }
        if ($bytes.Length -lt 52 -or $bytes[0] -ne 127 -or [Text.Encoding]::ASCII.GetString($bytes,1,3) -ne 'ELF' -or
            $bytes[4] -ne 1 -or $bytes[5] -ne 1 -or [BitConverter]::ToUInt16($bytes,16) -ne $kind -or
            [BitConverter]::ToUInt16($bytes,18) -ne 40) { throw "Invalid target ELF: $file" }
    }
    if ($LabBuild) {
        & python tools/check_guard_binary.py build/lab/nbtpm-boot-guard
        if ($LASTEXITCODE -ne 0) { throw 'Guard still requires shared libraries or has an invalid ELF layout' }
        & python tools/check_guard_binary.py build/lab/nbtpm-recovery-probe
        if ($LASTEXITCODE -ne 0) { throw 'Recovery probe must be a static ARM executable' }
    }
    & python tools/bundle.py
    if ($LASTEXITCODE -ne 0) { throw 'Bundle verification failed' }
    if ($LabBuild) { Write-Output 'Lab binaries compiled but NOT packaged for installation. HMI allowlist is empty.' }
} finally {
    Pop-Location
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key],'Process') }
}
