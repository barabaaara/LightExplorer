#Requires -Version 7.2
[CmdletBinding(DefaultParameterSetName='Create', SupportsShouldProcess)]
param(
    [Parameter(ParameterSetName='Create')][switch]$IncludeStress,
    [Parameter(Mandatory,ParameterSetName='Remove')][string]$Remove
)
$ErrorActionPreference = 'Stop'
$base = [IO.Path]::GetFullPath([IO.Path]::Combine([IO.Path]::GetTempPath(), 'LightExplorer.PoC'))
$marker = '.light-explorer-fixture'

function Assert-OrdinaryPath([string]$Path) {
    $current = $Path
    while ($null -ne $current) {
        if ([IO.Path]::Exists($current) -and
            ([IO.File]::GetAttributes($current) -band [IO.FileAttributes]::ReparsePoint)) {
            throw '再解析ポイントを含むパスは使用できません。'
        }
        $current = [IO.Path]::GetDirectoryName($current)
    }
}

if ($PSCmdlet.ParameterSetName -eq 'Remove') {
    $target = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath($Remove))
    $id = [IO.Path]::GetFileName($target)
    if (![string]::Equals([IO.Path]::GetDirectoryName($target), $base, [StringComparison]::OrdinalIgnoreCase) -or
        $id -cnotmatch '^[a-f0-9]{32}$') { throw '削除対象は検証ルート直下の生成済みディレクトリに限ります。' }
    $stamp = [IO.Path]::Combine($target, $marker)
    Assert-OrdinaryPath $stamp
    if (![IO.File]::Exists($stamp) -or ([IO.FileInfo]::new($stamp)).Length -ne 32 -or
        [IO.File]::ReadAllText($stamp) -cne $id) { throw '生成マーカーが一致しません。' }
    $stack = [Collections.Generic.Stack[string]]::new()
    $directories = [Collections.Generic.List[string]]::new()
    $files = [Collections.Generic.List[string]]::new()
    $stack.Push($target)
    while ($stack.Count -gt 0) {
        $dir = $stack.Pop()
        $directories.Add($dir)
        foreach ($entry in [IO.Directory]::EnumerateFileSystemEntries($dir)) {
            $attribute = [IO.File]::GetAttributes($entry)
            if ($attribute -band [IO.FileAttributes]::ReparsePoint) { throw '検証データ内に再解析ポイントが見つかりました。' }
            if ($attribute -band [IO.FileAttributes]::Directory) { $stack.Push($entry) }
            elseif ($entry -cne $stamp) { $files.Add($entry) }
        }
    }
    if ($PSCmdlet.ShouldProcess($target, '検証用ダミーデータを削除')) {
        foreach ($file in $files) {
            Assert-OrdinaryPath $file
            [IO.File]::Delete($file)
        }
        for ($i = $directories.Count - 1; $i -gt 0; $i--) {
            Assert-OrdinaryPath $directories[$i]
            [IO.Directory]::Delete($directories[$i], $false)
        }
        Assert-OrdinaryPath $stamp
        [IO.File]::Delete($stamp)
        [IO.Directory]::Delete($target, $false)
    }
    return
}

Assert-OrdinaryPath $base
$drive = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($base))
$minimumFree = if ($IncludeStress) { 1GB } else { 256MB }
if ($drive.AvailableFreeSpace -lt $minimumFree) { throw '空き容量が不足しています。' }
$id = [guid]::NewGuid().ToString('N')
$target = [IO.Path]::Combine($base, $id)
if (!$PSCmdlet.ShouldProcess($target, '専用の検証データを生成')) { return }
[IO.Directory]::CreateDirectory($target) | Out-Null
$stamp = [IO.Path]::Combine($target, $marker)
$file = [IO.File]::Open($stamp, [IO.FileMode]::CreateNew)
try { $file.Write([Text.Encoding]::ASCII.GetBytes($id)) } finally { $file.Dispose() }

function New-Dummy([string]$Path) {
    [IO.File]::Open($Path, [IO.FileMode]::CreateNew).Dispose()
}
function New-FlatFolder([string]$Name, [int]$Count) {
    $folder = [IO.Directory]::CreateDirectory([IO.Path]::Combine($target, $Name)).FullName
    $extensions = @('txt','csv','log','bin','json')
    for ($i = 0; $i -lt $Count; $i++) {
        New-Dummy ([IO.Path]::Combine($folder, ('item-{0}.{1}' -f $i, $extensions[$i % $extensions.Length])))
    }
}
try {
    foreach ($n in @(0, 10, 50, 500)) { New-FlatFolder "files-$n" $n }
    foreach ($n in @(100, 1000, 10000)) { New-FlatFolder "files-$n" $n }
    foreach ($alias in 101..109) { New-FlatFolder "files-$alias" 100 }
    if ($IncludeStress) { New-FlatFolder 'files-100000' 100000 }
    $search = [IO.Directory]::CreateDirectory([IO.Path]::Combine($target, 'search')).FullName
    foreach ($sub in 1..8) {
        $nested = [IO.Directory]::CreateDirectory([IO.Path]::Combine($search, "階層-$sub", '第2階層', '第3階層')).FullName
        foreach ($i in 1..64) { New-Dummy ([IO.Path]::Combine($nested, "日本語一致-$i.TXT")) }
        New-Dummy ([IO.Path]::Combine($nested, '対象外.bin'))
    }
    New-Dummy ([IO.Path]::Combine($search, ('長い名前-' + ('a' * 155) + '.txt')))
    foreach ($kind in @('source','destination')) {
        [IO.Directory]::CreateDirectory([IO.Path]::Combine($target, 'ops', $kind)) | Out-Null
    }
}
catch {
    Write-Warning "生成途中の検証ディレクトリを再確認してください。 $target"
    throw
}
$target
