#Requires -Version 7.2
param([string]$Path, [switch]$NativeTree, [switch]$NativeMenu, [switch]$NoSession, [switch]$Published)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
$exe = if ($Published) { Join-Path $repo 'artifacts/publish/self-contained/LightExplorer.App.exe' }
    else { Join-Path $repo 'src/LightExplorer.App/bin/Release/net10.0-windows/LightExplorer.App.exe' }
$arguments = [Collections.Generic.List[string]]::new()
if ($Path) { $arguments.AddRange([string[]]@('--path', [IO.Path]::GetFullPath($Path))) }
if ($NativeTree) { $arguments.AddRange([string[]]@('--tree', 'shell')) }
if ($NativeMenu) { $arguments.Add('--native-menu') }
if ($NoSession) { $arguments.Add('--no-session') }
$start = [Diagnostics.ProcessStartInfo]::new($exe)
$start.UseShellExecute = $false
foreach ($argument in $arguments) { $start.ArgumentList.Add($argument) }
[Diagnostics.Process]::Start($start) | Out-Null
