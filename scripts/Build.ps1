#Requires -Version 7.2
param([ValidateSet('Debug','Release')][string]$Configuration='Release', [switch]$Offline)
$ErrorActionPreference = 'Stop'
$buildArgs = @('build', (Join-Path $PSScriptRoot '../LightExplorer.slnx'), '-c', $Configuration,
    '-m:1', '-p:UseSharedCompilation=false', '-p:RestoreLockedMode=true')
if ($Offline) { $buildArgs += @('--ignore-failed-sources', '-p:NuGetAudit=false') }
& dotnet @buildArgs
if ($LASTEXITCODE -ne 0) { throw "ビルド失敗 ($LASTEXITCODE)" }
