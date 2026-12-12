#Requires -Version 7.2
[CmdletBinding()]
param([string]$Directory = (Join-Path (Split-Path $PSScriptRoot) 'artifacts/explorer-browser'))

$ErrorActionPreference = 'Stop'

function Get-SeriesSummary([double[]]$Values) {
    if (!$Values.Count) { return }
    $ordered = @($Values | Sort-Object)
    $n = $ordered.Count
    $median = if ($n % 2) { $ordered[[int][Math]::Floor($n / 2)] } else {
        ($ordered[$n / 2 - 1] + $ordered[$n / 2]) / 2
    }
    [ordered]@{
        N = $n
        Min = $ordered[0]
        Mean = ($ordered | Measure-Object -Average).Average
        Median = $median
        P95 = $ordered[[int][Math]::Ceiling(.95 * $n) - 1]
        Max = $ordered[-1]
    }
}

$result = [ordered]@{}
foreach ($folder in Get-ChildItem -LiteralPath $Directory -Directory | Where-Object Name -Match '^(compare-|startup-|readonly-soak$)') {
    $runs = @(Get-ChildItem -LiteralPath $folder.FullName -Filter 'sample-*.json' -File | Sort-Object Name |
        ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json })
    if (!$runs.Count) { continue }
    $durations = [ordered]@{}
    foreach ($case in $runs.durations | Group-Object Case) {
        $group = $case.Group
        $durations[$case.Name] = [ordered]@{
            ApiMilliseconds = Get-SeriesSummary $group.ApiMilliseconds
            CountMilliseconds = Get-SeriesSummary @($group | Where-Object CountMilliseconds -GT 0 | ForEach-Object CountMilliseconds)
        }
        if ($case.Name -like 'switch/*') {
            $steady = @($runs | ForEach-Object {
                $_.durations | Where-Object Case -EQ $case.Name | Select-Object -Skip 2 | ForEach-Object CountMilliseconds
            })
            $durations[$case.Name].AfterFirstTwoMilliseconds = Get-SeriesSummary $steady
        }
    }
    $result[$folder.Name] = [ordered]@{
        ProcessRuns = $runs.Count
        Mode = $runs[0].mode
        Durations = $durations
        Resources = @($runs.resources)
        Checks = @($runs.checks)
    }
}
$result | ConvertTo-Json -Depth 12
