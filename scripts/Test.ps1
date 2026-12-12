#Requires -Version 7.2
param([ValidateSet('Debug','Release')][string]$Configuration='Release', [switch]$FixtureSmoke,
    [switch]$ExplorerBrowser, [string]$ExplorerResults, [string]$ResultsDirectory)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
$binary = Join-Path $repo "tests/LightExplorer.Tests/bin/$Configuration/net10.0/LightExplorer.Tests.dll"
if (!$ResultsDirectory) { $ResultsDirectory = Join-Path $repo 'artifacts/test-results' }
$results = [IO.Directory]::CreateDirectory($ResultsDirectory).FullName
& dotnet $binary -result-xml (Join-Path $results "$Configuration-xunit.xml")
if ($LASTEXITCODE -ne 0) { throw "テスト失敗 ($LASTEXITCODE)" }
if ($FixtureSmoke -or $ExplorerBrowser) {
    $generator = Join-Path $repo 'tools/TestDataGenerator.ps1'
    $refused = $false
    try { & $generator -Remove $repo -WhatIf }
    catch { $refused = $true }
    if (!$refused) { throw '検証領域外の削除要求が拒否されませんでした。' }
    $root = & $generator
    try {
        foreach ($size in 100,1000,10000) {
            $actual = [Linq.Enumerable]::Count([IO.Directory]::EnumerateFiles((Join-Path $root "files-$size")))
            if ($actual -ne $size) { throw "ダミー件数が不一致 ($size / $actual)" }
        }
        if (Test-Path -LiteralPath (Join-Path $root 'files-100000')) { throw '明示指定なしに10万件が生成されました。' }
        if ($ExplorerBrowser) {
            if (!$ExplorerResults) { $ExplorerResults = Join-Path $results ('explorer-' + (Get-Date -Format yyyyMMdd-HHmmss)) }
            $app = Join-Path $repo "src/LightExplorer.App/bin/$Configuration/net10.0-windows/LightExplorer.App.exe"
            $evidence = & (Join-Path $PSScriptRoot 'RunBenchmark.ps1') -Executable $app -DataRoot $root `
                -Scenario tabs -Iterations 2 -ExplorerViews 1 -OutputDirectory $ExplorerResults
            $checks = (Get-Content -LiteralPath $evidence -Raw | ConvertFrom-Json).checks
            foreach ($name in 'computerOpened','computerParentBlocked','selectionSurvivesSwitch','sameFolderTabsDoNotShareSelection',
                'sameFolderSelectionRestored','latestTabWins','searchJapaneseWildcard','activeHistoryIndependent') {
                if ($checks.$name -ne $true) { throw "ExplorerBrowser 回帰試験失敗 ($name)" }
            }
            if ($checks.computerItems -lt 1 -or $checks.nativeViewMode -ne 4 -or
                'NamespaceTreeControl' -notin $checks.nativeChildWindowClasses -or
                $checks.nativeSearchProjection.Added -ne 20 -or $checks.nativeSearchProjection.Count -ne 20) {
                throw 'ExplorerBrowser のPC・一覧・ツリー・検索結果を確認できませんでした。'
            }
            Write-Output "ExplorerBrowser 回帰試験合格 $evidence"
        }
    }
    finally { & $generator -Remove $root }
    if (Test-Path -LiteralPath $root) { throw '検証ディレクトリが残っています。' }
    Write-Output '検証データの件数、削除先の制限、後片付けを確認しました。'
}
