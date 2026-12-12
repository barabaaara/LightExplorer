#Requires -Version 7.2
param([switch]$Offline, [switch]$ReadyToRun, [string]$OutputRoot)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
$project = Join-Path $repo 'src/LightExplorer.App/LightExplorer.App.csproj'
if (!$OutputRoot) { $OutputRoot = Join-Path $repo 'artifacts/publish' }
foreach ($kind in @('framework-dependent', 'self-contained')) {
    $output = Join-Path $OutputRoot $kind
    $publishArgs = @('publish', $project, '-c', 'Release', '-r', 'win-x64',
        '--self-contained', ($kind -eq 'self-contained').ToString().ToLowerInvariant(), '-o', $output,
        '-m:1', '-p:UseSharedCompilation=false', '-p:RestoreLockedMode=true')
    if ($Offline) { $publishArgs += @('--ignore-failed-sources', '-p:NuGetAudit=false') }
    if ($ReadyToRun) { $publishArgs += '-p:PublishReadyToRun=true' }
    & dotnet @publishArgs
    if ($LASTEXITCODE -ne 0) { throw "発行失敗 ($kind $LASTEXITCODE)" }
    $packageDirectory = (dotnet nuget locals global-packages --list | Select-Object -First 1) -replace '^.*?:\s+', ''
    if ($env:NUGET_PACKAGES) { $packageDirectory = $env:NUGET_PACKAGES }
    $toolkit = Join-Path $packageDirectory 'communitytoolkit.mvvm/8.4.2'
    Copy-Item -LiteralPath (Join-Path $toolkit 'License.md') -Destination (Join-Path $output 'CommunityToolkit.Mvvm.LICENSE.md')
    Copy-Item -LiteralPath (Join-Path $toolkit 'ThirdPartyNotices.txt') -Destination (Join-Path $output 'CommunityToolkit.Mvvm.NOTICES.txt')
    $files = @(Get-ChildItem -LiteralPath $output -Recurse -File)
    [pscustomobject]@{ Mode = $kind; Files = $files.Count; Bytes = ($files | Measure-Object Length -Sum).Sum }
}
