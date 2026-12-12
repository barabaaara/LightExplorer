using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Media;
using LightExplorer.Core;

namespace LightExplorer.App;

internal static class ExplorerBenchmark
{
    private sealed record Duration(string Case, double ApiMilliseconds, double CountMilliseconds, int Count);
    private sealed record Resources(string Case, double Seconds, long WorkingSet, long? PrivateWorkingSet, long PrivateBytes,
        long ManagedBytes, int Threads, int Handles, int Gdi, int User, double CpuSeconds, int LiveHosts);

    public static async Task RunAsync(MainWindow window, string root, string output, long started, string[] args)
    {
        using var process = Process.GetCurrentProcess();
        var durations = new List<Duration>();
        var resources = new List<Resources>();
        var checks = new Dictionary<string, object>();
        var shell = window.ShellTrial is not null;
        var scenario = args.FirstOrDefault(arg => arg.StartsWith("--scenario=", StringComparison.Ordinal))?[11..];
        var iterations = Math.Clamp(IntArgument("iterations", 10), 1, 100);
        await window.InitialLoad.WaitAsync(TimeSpan.FromSeconds(20));
        var reference = window.Model.Active ?? throw new InvalidOperationException("Missing initial tab.");
        var startupApi = Time();
        await WaitForCount(100);
        durations.Add(new("startup/100", startupApi, Time(), 100));
        Snapshot("startup");
        var initialGdi = resources[^1].Gdi;

        if (scenario != "startup")
        {
            if (shell)
            {
                await window.NavigateAsync(ExplorerInterop.ComputerLocation);
                for (var i = 0; i < 40 && window.ActiveExplorer?.Count() <= 0; i++) await Task.Delay(50);
                checks["computerOpened"] = window.ActiveExplorer?.CurrentLocation == ExplorerInterop.ComputerLocation;
                checks["computerItems"] = window.ActiveExplorer?.Count() ?? -1;
                checks["computerParentBlocked"] = !window.ShellTrial!.Allows(Path.GetPathRoot(root)!);
                Snapshot("computer");
                await window.NavigateAsync(Folder(100));
                await WaitForCount(100);
                checks["nativeViewMode"] = window.ActiveExplorer?.Mode ?? 0;
                checks["navigationPaneQueries"] = window.ActiveExplorer?.PaneQueries ?? 0;
                checks["nativeFolderViewsCreated"] = window.ActiveExplorer?.ViewCount ?? 0;
                checks["nativeChildWindowClasses"] = window.ActiveExplorer?.ChildClasses() ?? [];
                var selected = Directory.EnumerateFiles(Folder(100)).Take(2).ToArray();
                if (window.ActiveExplorer is { } host) await host.RestoreSelectionAsync(selected);
                await Task.Delay(30);
                checks["nativeSelectionCount"] = window.ActiveExplorer?.Count(1) ?? -1;
                var other = window.AddNewTab(Folder(101));
                await window.SwitchAsync(other);
                await window.SwitchAsync(reference);
                checks["selectionSurvivesSwitch"] = window.ActiveExplorer?.ReadSelection().ToHashSet(StringComparer.OrdinalIgnoreCase)
                    .SetEquals(selected) == true;
                await window.CloseAsync(other);
                var same = window.AddNewTab(Folder(100));
                await window.SwitchAsync(same);
                checks["sameFolderTabsDoNotShareSelection"] = window.ActiveExplorer?.Count(1) == 0;
                await window.SwitchAsync(reference);
                checks["sameFolderSelectionRestored"] = window.ActiveExplorer?.Count(1) == 2;
                var obsolete = window.NavigateAsync(Folder(10000));
                var latest = window.SwitchAsync(same);
                await Task.WhenAll(obsolete, latest);
                await WaitForCount(100);
                checks["latestTabWins"] = window.Model.Active == same && window.ActiveExplorer?.CurrentLocation == Folder(100);
                await window.CloseAsync(same);
                await window.SwitchAsync(reference);
            }

            var samples = scenario == "soak" ? 1 : iterations;
            foreach (var size in new[] { 100, 1000, 10000 })
                for (var i = 0; i < samples; i++)
                {
                    await window.NavigateAsync(Folder(101));
                    await Measure($"navigate/{size}", size, () => window.NavigateAsync(Folder(size)));
                }
            if (args.Contains("--stress"))
            {
                await Measure("navigate/100000", 100000, () => window.NavigateAsync(Folder(100000)));
                Snapshot("100000");
            }
            await window.NavigateAsync(Path.Combine(root, "search"));
            var searchStart = Time();
            await window.SearchAsync("日本語一致-1?.TXT");
            durations.Add(new("recursive-search", Time() - searchStart, Time() - searchStart, window.Model.Rows.Length));
            checks["searchJapaneseWildcard"] = window.Model.Rows.Length > 0 &&
                window.Model.Rows.All(row => row.Name.StartsWith("日本語一致-1", StringComparison.Ordinal));
            if (shell)
            {
                try
                {
                    var projection = await window.ProbeNativeResultsAsync(window.Model.Rows.Take(20).Select(row => row.FullPath).ToArray());
                    checks["nativeSearchProjection"] = new { projection.Added, projection.Count };
                }
                catch (Exception ex) when (ex is COMException or InvalidCastException or TimeoutException)
                {
                    checks["nativeSearchProjectionError"] = $"0x{ex.HResult:X8}";
                }
            }
            await window.NavigateAsync(Folder(100));
            await WaitForCount(100);
            var tabs = new List<TabState> { reference };
            var protectedStop = false;
            foreach (var size in new[] { 1, 5, 10, 20, 30 })
            {
                while (tabs.Count < size)
                {
                    var tick = Time();
                    var tab = window.AddNewTab(Folder(101 + (tabs.Count - 1) % 9));
                    durations.Add(new($"add/{size}", Time() - tick, 0, 0));
                    tabs.Add(tab);
                    // Materialize each retained view, not merely the tab header.
                    await Measure($"activate/{size}", 100, () => window.SwitchAsync(tab));
                    if (GuardReached()) { protectedStop = true; break; }
                }
                if (!protectedStop && size > 1)
                    for (var i = 0; i < iterations; i++)
                        await Measure($"switch/{size}", 100, () => window.SwitchAsync(tabs[i % 2]));
                await Task.Delay(120);
                Snapshot($"tabs/{tabs.Count}");
                if (protectedStop || GuardReached())
                {
                    checks["guard"] = $"tabs/{tabs.Count}";
                    break;
                }
            }
            await window.SwitchAsync(reference);
            foreach (var tab in tabs.Skip(1))
            {
                var tick = Time();
                await window.CloseAsync(tab);
                durations.Add(new("close", Time() - tick, 0, 0));
            }
            await Task.Delay(300);
            Snapshot("after-close");
            checks["activeHistoryIndependent"] = window.Model.Active == reference &&
                tabs.Skip(1).All(tab => !tab.CanBack && !tab.CanForward) && reference.CanBack;

            if (!checks.ContainsKey("guard") && scenario == "soak")
            {
                var alternate = window.AddNewTab(Folder(101));
                var seconds = Math.Clamp(IntArgument("seconds", 120), 5, 7200);
                var soakStart = Time();
                var deadline = soakStart + seconds * 1000;
                var cycles = 0;
                while (Time() < deadline && !GuardReached())
                {
                    await Measure("soak/switch", 100, () => window.SwitchAsync(alternate));
                    await Measure("soak/switch", 100, () => window.SwitchAsync(reference));
                    await Measure("soak/navigate", 1000, () => window.NavigateAsync(Folder(1000)));
                    await Measure("soak/navigate", 100, () => window.NavigateAsync(Folder(100)));
                    if (++cycles % 5 == 0) Snapshot("soak");
                    await Task.Delay(650);
                }
                checks["viewOnlySoakIterations"] = cycles;
                checks["viewOnlySoakSeconds"] = (Time() - soakStart) / 1000;
                checks["guard"] = GuardReached();
                await window.CloseAsync(alternate);
                Snapshot("soak-end");
            }

            if (scenario == "standard")
            {
                Snapshot("idle-start");
                await Task.Delay(TimeSpan.FromSeconds(60));
                Snapshot("idle-end");
                var before = resources[^2];
                var after = resources[^1];
                checks["idleCpuPercent"] = (after.CpuSeconds - before.CpuSeconds) /
                    (after.Seconds - before.Seconds) / Environment.ProcessorCount * 100;
            }
        }

        var dpi = VisualTreeHelper.GetDpi(window);
        await using var result = File.Open(output, FileMode.CreateNew);
        await JsonSerializer.SerializeAsync(result, new
        {
            mode = window.ShellTrial is { } trial ? new { trial.Limit, trial.KeepPerTab, trial.Frames } : null,
            os = Environment.OSVersion.VersionString, runtime = RuntimeInformation.FrameworkDescription,
            dpi.PixelsPerInchX, dpi.PixelsPerInchY, scenario, durations, resources, checks
        }, new JsonSerializerOptions { WriteIndented = true });

        string Folder(int count) => Path.Combine(root, $"files-{count}");
        double Time() => Stopwatch.GetElapsedTime(started).TotalMilliseconds;
        int CurrentCount() => shell ? window.ActiveExplorer?.Count() ?? -1 : window.Model.Rows.Length;
        int IntArgument(string name, int fallback) => int.TryParse(
            args.FirstOrDefault(arg => arg.StartsWith($"--{name}=", StringComparison.Ordinal))?[(name.Length + 3)..],
            out var value) ? value : fallback;

        async Task WaitForCount(int expected)
        {
            var deadline = Time() + 12_000;
            while (CurrentCount() != expected)
            {
                if (Time() >= deadline) throw new TimeoutException($"Folder count {CurrentCount()} did not reach {expected}.");
                await Task.Delay(15);
            }
        }

        async Task Measure(string name, int expected, Func<Task> action)
        {
            var tick = Time();
            await action();
            var api = Time() - tick;
            await WaitForCount(expected);
            durations.Add(new(name, api, Time() - tick, expected));
        }

        bool GuardReached()
        {
            process.Refresh();
            return process.WorkingSet64 >= 600L * 1024 * 1024 || Benchmark.GetGuiResources(process.Handle, 0) >= initialGdi + 100;
        }

        void Snapshot(string name)
        {
            process.Refresh();
            resources.Add(new(name, Time() / 1000, process.WorkingSet64, Benchmark.PrivateWorkingSet(process.Handle),
                process.PrivateMemorySize64, GC.GetTotalMemory(false), process.Threads.Count, process.HandleCount,
                (int)Benchmark.GetGuiResources(process.Handle, 0), (int)Benchmark.GetGuiResources(process.Handle, 1),
                process.TotalProcessorTime.TotalSeconds, window.ExplorerHosts));
        }
    }
}
