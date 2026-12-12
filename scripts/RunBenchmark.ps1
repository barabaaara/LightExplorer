#Requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$DataRoot,
    [ValidateSet('standard','matrix','tabs','soak','startup','tree','shell','g1-load','g1-cache','g1-recovery','g1-safety','g1-network','g1-layout','g1-regression')][string]$Scenario='standard',
    [ValidateRange(1,100)][int]$Iterations=30,
    [ValidateRange(1,30)][int]$Launches=1,
    [ValidateRange(5,7200)][int]$Seconds=1800,
    [ValidateSet('Recycling','Standard','None')][string]$Virtualization='Recycling',
    [ValidateSet('build','framework-dependent','self-contained')][string]$Distribution='build',
    [ValidateRange(100,100000)][int]$MaxRows=100000,
    [switch]$Stress, [switch]$Idle, [switch]$NativeTree, [switch]$NoIcons, [switch]$Capture,
    [switch]$WithoutShell, [switch]$ShellOnly, [switch]$KeepSize,
    [ValidateSet('default','all','progressive','hybrid')][string]$LoadMode='default',
    [ValidateRange(1,1024)][int]$FirstRows=128,
    [ValidateRange(1,250)][int]$FirstMilliseconds=40,
    [ValidateRange(0,3)][int]$CacheTabs=3,
    [ValidateRange(0,20)][int]$CacheMiB=20,
    [ValidateSet(2,4,8)][int]$IconMiB=8,
    [ValidateSet('0','0.5','1')][string]$Prefetch='0.5',
    [ValidateSet('tabs','switch','navigate','scroll','sort','search','resize','watch','rename','copy','move')][string[]]$SkipStep,
    [switch]$WithTransfers, [switch]$FinalTransfers, [switch]$CachePressure, [switch]$ScanVirtualMemory, [switch]$SoftwareRendering,
    [switch]$ExplorerComparison,
    [ValidateSet('1','2','3','all')][string]$ExplorerViews,
    [switch]$ExplorerListOnly,
    [switch]$ExplorerNetworkProbe, [switch]$ExplorerLocalRecovery, [switch]$ExplorerProbeSyncWait,
    [switch]$ExplorerInputProbe, [switch]$ExplorerNavigationProbe,
    [string]$ExplorerNavigationProbeRoot,
    [string]$Executable,
    [string]$OutputDirectory
)
$ErrorActionPreference = 'Stop'
if ($Stress -and $Virtualization -eq 'None') { Write-Warning '10万件を全展開するため、著しいメモリ消費が発生します。' }
if (($WithoutShell -and $ShellOnly) -or (($WithoutShell -or $ShellOnly) -and $Scenario -ne 'soak')) {
    throw 'Shell の切り分けは soak シナリオで片方だけ指定できます。'
}
if (($ExplorerNetworkProbe -or $ExplorerLocalRecovery -or $ExplorerProbeSyncWait -or $ExplorerInputProbe -or $ExplorerNavigationProbe) -and !$ExplorerViews) {
    throw 'ExplorerBrowser の診断試験には ExplorerViews を指定してください。'
}
if ($ExplorerInputProbe -and ($ExplorerViews -ne '1' -or $ExplorerNetworkProbe)) {
    throw 'HWND入力試験は単一共有の専用ケースです。'
}
if ($ExplorerNavigationProbe -and ($ExplorerViews -ne '1' -or $ExplorerInputProbe -or $ExplorerNetworkProbe)) {
    throw 'Shell ナビゲーション試験は単一共有の専用ケースです。'
}
if ($ExplorerNavigationProbeRoot -and !$ExplorerNavigationProbe) {
    throw '追加の生成ルートは Shell ナビゲーション試験で指定してください。'
}
if ($ExplorerProbeSyncWait -and !$ExplorerNetworkProbe) {
    throw '同期停止の模擬はネットワーク試験モードで指定してください。'
}
$repo = Split-Path $PSScriptRoot
$exe = if ($Executable) {
    [IO.Path]::GetFullPath($Executable)
} elseif ($Distribution -eq 'build') {
    Join-Path $repo 'src/LightExplorer.App/bin/Release/net10.0-windows/LightExplorer.App.exe'
} else { Join-Path $repo "artifacts/publish/$Distribution/LightExplorer.App.exe" }
if (!$OutputDirectory) { $OutputDirectory = Join-Path $repo "artifacts/benchmarks/$Scenario-$(Get-Date -Format yyyyMMdd-HHmmss)" }
$OutputDirectory = [IO.Directory]::CreateDirectory($OutputDirectory).FullName
for ($i = 1; $i -le $Launches; $i++) {
    $result = Join-Path $OutputDirectory ('sample-{0:D2}.json' -f $i)
    if ([IO.Path]::Exists($result) -or [IO.Path]::Exists("$result.error")) { throw '計測結果の出力先が既に存在します。' }
    $arguments = @('--benchmark', [IO.Path]::GetFullPath($DataRoot), '--output', $result,
        "--scenario=$Scenario", "--iterations=$Iterations", "--seconds=$Seconds", "--max-rows=$MaxRows",
        "--load-mode=$LoadMode", "--first-rows=$FirstRows", "--first-ms=$FirstMilliseconds",
        "--cache-tabs=$CacheTabs", "--cache-mib=$CacheMiB", "--icon-mib=$IconMiB", "--prefetch=$Prefetch")
    if ($Virtualization -eq 'None') { $arguments += '--no-virtualization' }
    if ($Virtualization -eq 'Standard') { $arguments += '--standard-virtualization' }
    if ($Stress) { $arguments += '--stress' }
    if ($Idle) { $arguments += '--idle' }
    if ($NoIcons) { $arguments += '--no-icons' }
    if ($Capture) { $arguments += '--capture' }
    if ($WithoutShell) { $arguments += '--without-shell' }
    if ($ShellOnly) { $arguments += '--shell-only' }
    if ($KeepSize) { $arguments += '--keep-size' }
    if ($SkipStep.Count) { $arguments += "--skip=$($SkipStep -join ',')" }
    if ($WithTransfers) { $arguments += '--with-transfers' }
    if ($FinalTransfers) { $arguments += '--with-transfers', '--final-transfers' }
    if ($CachePressure) { $arguments += '--cache-pressure' }
    if ($ScanVirtualMemory) { $arguments += '--vm-scan' }
    if ($SoftwareRendering) { $arguments += '--software-rendering' }
    if ($NativeTree) { $arguments += @('--tree','shell') }
    if ($ExplorerComparison -or $ExplorerViews) { $arguments += '--explorer-comparison' }
    if ($ExplorerViews) { $arguments += '--explorer-browser', [IO.Path]::GetFullPath($DataRoot), '--explorer-views', $ExplorerViews }
    if ($ExplorerListOnly) { $arguments += '--explorer-list-only' }
    if ($ExplorerNetworkProbe) { $arguments += '--explorer-network-probe', '--explorer-network-log', "$result.trace.jsonl" }
    if ($ExplorerInputProbe) { $arguments += '--explorer-input-probe', '--explorer-network-log', "$result.trace.jsonl" }
    if ($ExplorerNavigationProbe) { $arguments += '--explorer-navigation-probe', '--explorer-network-log', "$result.trace.jsonl" }
    if ($ExplorerNavigationProbeRoot) { $arguments += '--explorer-probe-root', [IO.Path]::GetFullPath($ExplorerNavigationProbeRoot) }
    if ($ExplorerLocalRecovery) { $arguments += '--explorer-local-recovery' }
    if ($ExplorerProbeSyncWait) { $arguments += '--probe-sync-wait' }
    $start = [Diagnostics.ProcessStartInfo]::new($exe)
    $start.UseShellExecute = $false
    foreach ($argument in $arguments) { $start.ArgumentList.Add($argument) }
    $process = [Diagnostics.Process]::Start($start)
    try {
        $comparison = $ExplorerComparison -or $ExplorerViews
        $timeout = if ($Scenario -in @('soak','g1-recovery')) { ($Seconds + 180) * 1000 } elseif ($comparison -or $Scenario -in @('standard','matrix','g1-load','g1-cache')) { 480000 } else { 60000 }
        if (!$process.WaitForExit($timeout)) {
            if (!$process.CloseMainWindow() -or !$process.WaitForExit(15000)) {
                throw "計測がタイムアウトしました。アプリを確認してください (PID $($process.Id))"
            }
            throw '計測がタイムアウトしました。'
        }
        if ($process.ExitCode -ne 0 -or !(Test-Path -LiteralPath $result)) {
            throw "計測失敗 ($($process.ExitCode))。 $result.error を確認してください。"
        }
        if ($Scenario -eq 'soak' -and !$comparison) {
            $metrics = (Get-Content -LiteralPath $result -Raw | ConvertFrom-Json).summaries
            if ('soak-actual-seconds' -notin $metrics.Metric) { throw "反復が中止されました。途中結果は $result に保存されています。" }
            if ('soak-resource-guard' -in $metrics.Metric) { Write-Warning 'リソースの増加を検出し、反復を早期終了しました。' }
        }
        $result
    }
    finally { $process.Dispose() }
}
