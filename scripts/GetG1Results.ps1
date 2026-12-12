#Requires -Version 7.2
[CmdletBinding()]
param(
    [string]$Before = (Join-Path $PSScriptRoot '../artifacts/g1/before'),
    [string]$After = (Join-Path $PSScriptRoot '../artifacts/g1/after'),
    [string]$Final,
    [string]$FinalPoc
)
$ErrorActionPreference = 'Stop'

function Read-Case([string]$Root, [string]$Case) {
    $path = Join-Path $Root "$Case/sample-01.json"
    if (Test-Path -LiteralPath $path -PathType Leaf) { Get-Content -LiteralPath $path -Raw | ConvertFrom-Json }
}

function Measure-Samples($Values) {
    $ordered = @($Values | Sort-Object)
    $n = $ordered.Count
    if ($n -eq 0) { return }
    [pscustomobject]@{
        N = $n
        Min = $ordered[0]
        Mean = ($ordered | Measure-Object -Average).Average
        Median = ($ordered[[int][math]::Floor(($n - 1) / 2)] + $ordered[[int][math]::Floor($n / 2)]) / 2
        P95 = $ordered[[int][math]::Ceiling(0.95 * $n) - 1]
        Max = $ordered[-1]
    }
}

function Read-Startup([string]$Root, [string]$Case) {
    $directory = Join-Path $Root $Case
    if (!(Test-Path -LiteralPath $directory -PathType Container)) { return }
    $runs = @(Get-ChildItem -LiteralPath $directory -Filter 'sample-*.json' -File |
        ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json })
    if (!$runs.Count) { return }
    $launch = @($runs.samples | Where-Object Metric -eq 'process-to-frame-proxy')
    $phases = @($runs.samples | Where-Object Metric -eq 'startup-phase' | Group-Object Condition |
        ForEach-Object { [pscustomobject]@{ Name = $_.Name; DurationMs = Measure-Samples $_.Group.Value } })
    [pscustomobject]@{
        DurationMs = Measure-Samples $launch.Value
        WorkingSet = Measure-Samples $runs.resources.Metrics.WorkingSet
        Phases = $phases
    }
}

function Read-Soak([string]$Root, [string]$Case) {
    $run = Read-Case $Root $Case
    if ($null -eq $run) { return }
    $start = $run.resources | Where-Object Condition -eq 'soak-start' | Select-Object -First 1
    $end = $run.resources[-1]
    $peak = $run.resources | Sort-Object { $_.Metrics.WorkingSet } -Descending | Select-Object -First 1
    $intervals = @($run.resources | Where-Object Condition -eq 'soak' |
        Group-Object { [int][math]::Floor(($_.Seconds - $start.Seconds) / 300) } |
        ForEach-Object {
            $first = $_.Group[0]
            $last = $_.Group[-1]
            $cpu = if ($last.Metrics.PSObject.Properties['ProcessCpuSeconds'] -and $last.Seconds -gt $first.Seconds) {
                100 * ($last.Metrics.ProcessCpuSeconds - $first.Metrics.ProcessCpuSeconds) /
                    ($last.Seconds - $first.Seconds) / $run.environment.ProcessorCount
            }
            [pscustomobject]@{
                OffsetSeconds = [int]$_.Name * 300
                Samples = $_.Count
                MeanWorkingSet = ($_.Group.Metrics.WorkingSet | Measure-Object -Average).Average
                MeanPrivateBytes = ($_.Group.Metrics.PrivateBytes | Measure-Object -Average).Average
                MeanGcLiveBytes = ($_.Group.Metrics.GcLiveBytes | Measure-Object -Average).Average
                MaxGdi = ($_.Group.Metrics.Gdi | Measure-Object -Maximum).Maximum
                MaxUser = ($_.Group.Metrics.User | Measure-Object -Maximum).Maximum
                MaxHandles = ($_.Group.Metrics.Handles | Measure-Object -Maximum).Maximum
                MaxThreads = ($_.Group.Metrics.Threads | Measure-Object -Maximum).Maximum
                MaxWatchers = ($_.Group.Metrics.Watchers | Measure-Object -Maximum).Maximum
                ProcessCpuPercent = $cpu
                Resources = @(foreach ($name in 'WorkingSet','PrivateWorkingSet','PrivateBytes','GcLiveBytes','Gdi','User','Handles','Threads','Watchers','SystemCpuPercent') {
                    $values = @($_.Group | ForEach-Object { $_.Metrics.$name } | Where-Object { $null -ne $_ })
                    if ($values.Count) {
                        $measure = $values | Measure-Object -Average -Minimum -Maximum
                        [pscustomobject]@{ Name = $name; Mean = $measure.Average; Min = $measure.Minimum; Max = $measure.Maximum }
                    }
                })
            }
        })
    [pscustomobject]@{
        ActualSeconds = ($run.summaries | Where-Object Metric -eq 'soak-actual-seconds').Max
        Iterations = ($run.summaries | Where-Object Metric -eq 'soak-iterations').Max
        ShellErrors = ($run.summaries | Where-Object Metric -eq 'soak-shell-errors').Max
        ShellOperations = @($run.summaries | Where-Object { $_.Metric -in 'shell-rename','shell-verified-rename',
            'shell-copy','shell-copy-single','shell-copy-multiple-and-folder','shell-move','shell-move-file-and-folder' })
        GuardTriggered = [bool]($run.summaries | Where-Object Metric -eq 'soak-resource-guard')
        Start = $start.Metrics
        Last = $end.Metrics
        LastCondition = $end.Condition
        MaxSampledWorkingSet = $peak.Metrics.WorkingSet
        ProcessLifetimePeakWorkingSet = ($run.resources.Metrics.PeakWorkingSet | Measure-Object -Maximum).Maximum
        Intervals = $intervals
    }
}

if ($FinalPoc) {
    $reference = Join-Path $PSScriptRoot '../artifacts/g1'
    $cases = 'baseline-standard','baseline-tabs','standard','software-standard','tabs','software-tabs','layout','recovery-C',
        'search-watch','simulated-network','safety','shell-menu','tree-wpf','tree-native'
    return [pscustomobject]@{
        ReferenceStartup = Read-Startup (Join-Path $reference 'final') 'published-startup'
        SameHostReferenceStartup = Read-Startup $FinalPoc 'baseline-startup'
        Startup = Read-Startup $FinalPoc 'startup'
        BeforeCopy = Read-Soak $FinalPoc 'before/copy'
        BeforeMove = Read-Soak $FinalPoc 'before/move'
        PreviousTransferSoak = Read-Soak (Join-Path $reference 'final') 'soak60-transfers'
        SoakA = Read-Soak $FinalPoc 'soak-A'
        SoakB = Read-Soak $FinalPoc 'soak-B'
        FinalTransferSmoke = Read-Soak $FinalPoc 'final-transfer-smoke'
        Benchmarks = @(foreach ($case in $cases) {
            $run = Read-Case $FinalPoc $case
            if ($run) { [pscustomobject]@{ Name = $case; Environment = $run.environment; Summary = $run.summaries; Resources = $run.resources } }
        })
    }
}

$baseline = Read-Case $Before 'standard'
$improved = Read-Case $After 'standard'
[pscustomobject]@{
    BeforeStartup = Read-Startup $Before 'startup'
    AfterStartup = Read-Startup $After 'startup'
    Deployment = @(foreach ($mode in 'framework-dependent','self-contained') {
        foreach ($variant in 'release','release-r2r') {
            $run = Read-Startup $After "startup-$variant-$mode"
            if ($run) { [pscustomobject]@{ Mode = $mode; Variant = $variant; Summary = $run } }
        }
    })
    BeforeRead = @($baseline.summaries | Where-Object Condition -Match '^(100|10000)/(all|progressive|hybrid)$')
    AfterRead = @($improved.summaries | Where-Object Condition -Match '^(100|10000)/(all|progressive|hybrid)$')
    BeforeSoak = Read-Soak $Before 'soak'
    AfterSoak = Read-Soak $After 'soak'
    TransferSoak = Read-Soak $After 'transfers'
    FinalPortableStartup = if ($Final) { Read-Startup $Final 'published-startup' }
    ExtendedTransferSoak = if ($Final) { Read-Soak $Final 'soak60-transfers' }
}
