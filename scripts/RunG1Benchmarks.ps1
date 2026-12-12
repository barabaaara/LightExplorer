#Requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DataRoot,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [string]$Executable,
    [switch]$Baseline,
    [switch]$NoSoak,
    [ValidateRange(1800,7200)][int]$SoakSeconds=1800
)
$ErrorActionPreference = 'Stop'
$runner = Join-Path $PSScriptRoot 'RunBenchmark.ps1'
$target = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $target) { throw 'G1 計測先は新しいディレクトリを指定してください。' }
[IO.Directory]::CreateDirectory($target) | Out-Null
$failures = [Collections.Generic.List[string]]::new()

function Invoke-Case([string]$Name, [hashtable]$Options) {
    $parameters = @{ DataRoot=$DataRoot; OutputDirectory=(Join-Path $target $Name) }
    if ($Executable) { $parameters.Executable = $Executable }
    foreach ($key in $Options.Keys) { $parameters[$key] = $Options[$key] }
    try { & $runner @parameters }
    catch { $failures.Add($Name); Write-Warning "計測ケース $Name が完了しませんでした。" }
}

Invoke-Case 'startup' @{Scenario='startup';Launches=30}
Invoke-Case 'standard' @{Scenario='standard';Stress=$true;Idle=$true}
Invoke-Case 'tabs' @{Scenario='tabs'}
if (!$NoSoak) { Invoke-Case 'soak' @{Scenario='soak';Seconds=$SoakSeconds} }

if (!$Baseline) {
    foreach ($mode in 'all','progressive','hybrid') {
        Invoke-Case "load-$mode" @{Scenario='g1-load';LoadMode=$mode;Stress=$true}
    }
    Invoke-Case 'load-hybrid32' @{Scenario='g1-load';LoadMode='hybrid';FirstRows=32;FirstMilliseconds=20;Iterations=10;MaxRows=10000}
    foreach ($budget in @(@{Count=3;Mib=20},@{Count=2;Mib=10},@{Count=1;Mib=5},@{Count=0;Mib=0})) {
        Invoke-Case "cache-$($budget.Count)" @{Scenario='g1-cache';CacheTabs=$budget.Count;CacheMiB=$budget.Mib}
    }
    Invoke-Case 'cache-pressure' @{Scenario='g1-cache';CachePressure=$true}
    foreach ($pages in '0','0.5','1') {
        Invoke-Case "prefetch-$pages" @{Scenario='matrix';Prefetch=$pages;Stress=$true}
    }
    foreach ($mib in 2,4,8) {
        Invoke-Case "icons-$mib" @{Scenario='matrix';IconMiB=$mib;MaxRows=10000;Iterations=3}
    }
    Invoke-Case 'recovery' @{Scenario='g1-recovery';Seconds=180;ScanVirtualMemory=$true}
    Invoke-Case 'safety' @{Scenario='g1-safety'}
    Invoke-Case 'network-simulated' @{Scenario='g1-network'}
    Invoke-Case 'regression' @{Scenario='g1-regression';Stress=$true}
    Invoke-Case 'tree-wpf' @{Scenario='tree'}
    Invoke-Case 'tree-native' @{Scenario='tree';NativeTree=$true}
    Invoke-Case 'layout' @{Scenario='g1-layout'}
    Invoke-Case 'isolation-no-icons' @{Scenario='soak';Seconds=60;NoIcons=$true;ScanVirtualMemory=$true}
    Invoke-Case 'isolation-no-shell' @{Scenario='soak';Seconds=60;WithoutShell=$true;ScanVirtualMemory=$true}
    Invoke-Case 'isolation-no-watch' @{Scenario='soak';Seconds=60;SkipStep=@('watch','rename');ScanVirtualMemory=$true}
    Invoke-Case 'isolation-no-resize' @{Scenario='soak';Seconds=60;KeepSize=$true;ScanVirtualMemory=$true}
    Invoke-Case 'isolation-software' @{Scenario='soak';Seconds=60;SoftwareRendering=$true;ScanVirtualMemory=$true}
    Invoke-Case 'isolation-shell-rename' @{Scenario='soak';Seconds=60;ShellOnly=$true;ScanVirtualMemory=$true}
    Invoke-Case 'transfers' @{Scenario='soak';Seconds=180;WithTransfers=$true;ScanVirtualMemory=$true}
}

if ($failures.Count) {
    $failures | Set-Content -LiteralPath (Join-Path $target 'incomplete-cases.txt')
    Write-Warning "$($failures.Count) 件のケースは未完了です。保存済みの JSON を確認してください。"
}
