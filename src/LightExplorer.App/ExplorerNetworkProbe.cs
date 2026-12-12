using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows.Threading;

namespace LightExplorer.App;

internal static class ExplorerNetworkProbe
{
    public static async Task RunNavigationAsync(MainWindow window, string fixture, string output, string? secondaryFixture)
    {
        await window.InitialLoad;
        var initial = Path.Combine(fixture, "files-100");
        var other = Path.Combine(secondaryFixture ?? fixture, "files-101");
        var pc = ExplorerInterop.ComputerLocation;
        var first = window.Model.Active ?? throw new InvalidOperationException("Missing initial tab.");
        var checks = new Dictionary<string, bool>();
        await window.NavigateAsync(pc);
        checks["pcInputRemainedDisabled"] = window.ActiveExplorer?.CaptureInput().Targets
            .SingleOrDefault(target => target.Role == "host")?.EnabledThroughAncestors == false;
        var unsolicitedHr = await (window.ActiveExplorer ?? throw new InvalidOperationException("Missing PC host."))
            .ProbeUnsolicitedAsync(other);
        await WaitForLocationAsync(other, 100);
        checks["shellCommitUpdatedTitle"] = first.Title == "files-101";
        await window.TravelAsync(-1);
        await WaitForLocationAsync(pc, null);
        await window.TravelAsync(-1);
        await WaitForLocationAsync(initial, 100);
        checks["historyCommittedOnce"] = !first.CanBack && first.CanForward;
        await window.TravelAsync(1);
        await WaitForLocationAsync(pc, null);
        await window.TravelAsync(1);
        await WaitForLocationAsync(other, 100);
        await window.ReloadAsync();
        await WaitForLocationAsync(other, 100);
        checks["refreshPreservedLocationAndHistory"] = first.CanBack && !first.CanForward;

        if (secondaryFixture is not null)
        {
            var denied = Path.Combine(secondaryFixture, "files-100");
            await window.ActiveExplorer!.ProbeUnsolicitedAsync(denied);
            var deadline = Stopwatch.GetTimestamp();
            while (Stopwatch.GetElapsedTime(deadline) < TimeSpan.FromSeconds(4) &&
                !window.Model.Status.Contains("試験範囲外", StringComparison.Ordinal))
                await Task.Delay(25);
            checks["outsideScopeShellDenied"] = window.Model.Status.Contains("試験範囲外", StringComparison.Ordinal) &&
                Same(first.Path, other) && Same(window.ActiveExplorer?.CurrentLocation, other);
        }

        await window.NavigateAsync(Path.GetDirectoryName(fixture)!);
        checks["outsideScopeDenied"] = window.Model.Status.Contains("試験範囲外", StringComparison.Ordinal) &&
            Same(window.Model.Address, other) && Same(first.Path, other) && Same(window.ActiveExplorer?.CurrentLocation, other);
        await window.NavigateAsync(Path.Combine(fixture, "never-generated"));
        checks["unavailablePreservedLocation"] = Same(first.Path, other) && Same(window.Model.Address, other);
        await window.ReloadAsync();
        await WaitForLocationAsync(other, 100);
        checks["reloadRecovered"] = true;

        var second = window.AddNewTab(other);
        await window.SwitchAsync(second);
        await WaitForLocationAsync(other, 100);
        checks["sameFolderTabsIndependent"] = !second.CanBack && first.CanBack;
        await window.SwitchAsync(first);
        window.ExplorerProbeDelay = 1200;
        var previous = window.NavigateAsync(pc);
        await Task.Delay(100);
        var latest = window.SwitchAsync(second);
        await Task.WhenAll(previous, latest);
        await WaitForLocationAsync(other, 100);
        checks["staleResultDiscarded"] = window.Model.Active == second && Same(first.Path, other) && !second.CanBack;
        using var file = File.Open(output, FileMode.CreateNew);
        JsonSerializer.Serialize(file, new { fixtureOnly = true, separateApprovedRoot = secondaryFixture is not null,
            unsolicitedHr, checks },
            new JsonSerializerOptions { WriteIndented = true });
        if (checks.Values.Any(result => !result)) throw new InvalidOperationException("Shell navigation regression.");

        async Task WaitForLocationAsync(string location, int? count)
        {
            var deadline = Stopwatch.GetTimestamp();
            while (Stopwatch.GetElapsedTime(deadline) < TimeSpan.FromSeconds(10))
            {
                if (!window.Model.Loading && Same(window.Model.Address, location) && Same(window.Model.Active?.Path, location) &&
                    window.ActiveExplorer is { } host && Same(host.CurrentLocation, location) && window.ShellViewVisible &&
                    (count is null || host.Count() == count)) return;
                await Task.Delay(25);
            }
            throw new TimeoutException("Expected location and view contents were not committed.");
        }

        static bool Same(string? actual, string expected) =>
            string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase);
    }

    public static async Task RunInputAsync(MainWindow window, string fixture, string output)
    {
        await window.InitialLoad;
        var pcTab = window.Model.Active ?? throw new InvalidOperationException("Missing initial tab.");
        var fileSystemHost = window.ActiveExplorer ?? throw new InvalidOperationException("Missing local host.");
        var localBefore = await SampleAsync(Path.Combine(fixture, "files-100"), false, "probe-local-before");

        await window.NavigateAsync(ExplorerInterop.ComputerLocation);
        var pcHost = window.ActiveExplorer;
        var pcFirst = await SampleAsync(ExplorerInterop.ComputerLocation, true, "probe-pc-first");

        var local = window.AddNewTab(Path.Combine(fixture, "files-101"));
        await window.SwitchAsync(local);
        var localAfter = await SampleAsync(local.Path, false, "probe-local-after");
        var sameHostForLocal = ReferenceEquals(pcHost, window.ActiveExplorer);

        await window.SwitchAsync(pcTab);
        var pcReturn = await SampleAsync(ExplorerInterop.ComputerLocation, true, "probe-pc-return");
        var sameHostForPc = ReferenceEquals(pcHost, window.ActiveExplorer);
        var trial = window.ShellTrial!;
        var frames = trial.Frames;
        var pcInputEnabled = trial.PcInputEnabled;
        var passed = Matches(localBefore.Input, false) && Matches(pcFirst.Input, true) &&
            Matches(localAfter.Input, false) && Matches(pcReturn.Input, true) &&
            ReferenceEquals(fileSystemHost, pcHost) && sameHostForLocal && sameHostForPc;
        using var file = File.Open(output, FileMode.CreateNew);
        JsonSerializer.Serialize(file, new { frames, pcInputEnabled, passed, sameHostForLocal, sameHostForPc,
            localBefore, pcFirst, localAfter, pcReturn }, new JsonSerializerOptions { WriteIndented = true });
        if (!passed) throw new InvalidOperationException("ExplorerBrowser input policy regression.");

        async Task<InputSample> SampleAsync(string location, bool pc, string phase)
        {
            var host = window.ActiveExplorer;
            if (host is null || host.CurrentLocation != location)
                throw new InvalidOperationException("Wrong ExplorerBrowser location.");
            var count = host.Count();
            for (var i = 0; i < 40 && (pc ? count <= 0 : count != 100); i++)
            {
                await Task.Delay(50);
                count = host.Count();
            }
            if (pc ? count <= 0 : count != 100) throw new InvalidOperationException("Unexpected Shell view count.");
            await Dispatcher.Yield(DispatcherPriority.Render);
            host.TraceInput(phase);
            return new(count, host.CaptureInput());
        }

        bool Matches(ExplorerInputSnapshot sample, bool pc)
        {
            var host = sample.Targets.Single(target => target.Role == "host");
            var disabled = pc && !pcInputEnabled;
            return sample.WpfHostEnabled && sample.WpfHitTestVisible && sample.WpfVisible &&
                sample.WpfWindowEnabled == true && !sample.Pending && host.Window.Visible &&
                host.Window.DisabledStyle == disabled && host.EnabledThroughAncestors != disabled &&
                sample.Targets.Any(target => target.Role == "list-container") &&
                sample.Targets.Any(target => target.Role == "pane-container") == frames &&
                sample.Targets.Where(target => target.Role != "host").All(target => target.EnabledThroughAncestors != disabled);
        }
    }

    private sealed record InputSample(int Count, ExplorerInputSnapshot Input);

    public static async Task RunAsync(MainWindow window, string fixture, string output, bool synchronous)
    {
        using var process = Process.GetCurrentProcess();
        await window.InitialLoad;
        var first = window.Model.Active ?? throw new InvalidOperationException("Missing initial tab.");
        var destination = Path.Combine(fixture, "files-101");
        var local = window.AddNewTab(destination);
        await window.SwitchAsync(local);
        await window.SwitchAsync(first);
        var before = Resources();

        window.ExplorerProbeDelay = 1600;
        window.ExplorerProbeSyncWait = synchronous;
        var start = Stopwatch.GetTimestamp();
        var waitFinishedMs = 0d;
        var interrupted = TrackNavigationAsync();
        await Task.Delay(100);
        var inputOpportunityMs = Stopwatch.GetElapsedTime(start).TotalMilliseconds;
        var switchStart = Stopwatch.GetTimestamp();
        await window.SwitchAsync(local);
        var wpf = window.RecoveryListVisible;
        var count = wpf ? window.Model.Rows.Length : window.ActiveExplorer?.Count() ?? -1;
        var correctContents = window.Model.Active == local && count == 100 &&
            (wpf ? window.Model.Rows.All(row => row.Parent == destination) :
                window.ActiveExplorer?.CurrentLocation == destination);
        await Dispatcher.Yield(DispatcherPriority.Render);
        var localReadyMs = Stopwatch.GetElapsedTime(switchStart).TotalMilliseconds;
        var completedBeforeLocal = interrupted.IsCompleted;
        window.NetworkTrace?.Mark(0, "probe-local-content", "confirmed", count);
        await interrupted;
        var oldResultsRejected = window.Model.Active == local &&
            (wpf ? window.RecoveryListVisible && window.Model.Rows.All(row => row.Parent == destination) :
                window.ActiveExplorer?.CurrentLocation == destination);
        await window.CloseAsync(first);

        // A pending native request stays owned by its STA after the tab disappears.
        var closingTab = window.AddNewTab(ExplorerInterop.ComputerLocation);
        var pendingClose = window.SwitchAsync(closingTab);
        await Task.Delay(100);
        var closeStart = Stopwatch.GetTimestamp();
        var closingTask = window.CloseAsync(closingTab);
        var tabRemoved = !window.Model.Tabs.Contains(closingTab);
        var tabRemovedMs = Stopwatch.GetElapsedTime(closeStart).TotalMilliseconds;
        await Task.WhenAll(closingTask, pendingClose);

        window.ExplorerProbeDelay = 0;
        window.ExplorerProbeSyncWait = false;
        await window.NavigateAsync(ExplorerInterop.ComputerLocation);
        for (var i = 0; i < 20 && window.ActiveExplorer?.Count() <= 0; i++) await Task.Delay(50);
        var pcUsableAfterWait = window.ActiveExplorer?.CurrentLocation == ExplorerInterop.ComputerLocation &&
            window.ActiveExplorer.Count() > 0;
        await window.NavigateAsync(destination);
        var after = Resources();

        window.ExplorerProbeDelay = 1600;
        var cancelled = window.NavigateAsync(ExplorerInterop.ComputerLocation);
        await Task.Delay(100);
        window.CancelReading();
        var cancelHidden = !window.ShellViewVisible && !cancelled.IsCompleted;
        await cancelled;
        window.ExplorerProbeDelay = 0;
        await window.ReloadAsync();
        var retryVisible = window.ShellViewVisible &&
            window.ActiveExplorer?.CurrentLocation == ExplorerInterop.ComputerLocation;

        await window.NavigateAsync(destination);
        var exitTab = window.AddNewTab(ExplorerInterop.ComputerLocation);
        window.ExplorerProbeDelay = 1600;
        var pendingExit = window.SwitchAsync(exitTab);
        await Task.Delay(100);
        var deferred = false;
        var closeClock = Stopwatch.GetTimestamp();
        CancelEventHandler observe = (_, e) => deferred = e.Cancel;
        window.Closing += observe;
        window.Close();
        window.Closing -= observe;
        var exitRequestMs = Stopwatch.GetElapsedTime(closeClock).TotalMilliseconds;
        // Save before releasing the pending navigation. The window closes itself after it returns.
        using (var file = File.Open(output, FileMode.CreateNew))
            JsonSerializer.Serialize(file, new
            {
                window.ShellTrial!.Limit, window.ShellTrial.Frames, window.ShellTrial.LocalRecovery, synchronous,
                inputOpportunityMs, localReadyMs, waitFinishedMs, completedBeforeLocal, wpf, count,
                correctContents, oldResultsRejected, tabRemoved, tabRemovedMs, pcUsableAfterWait,
                cancelHidden, retryVisible, deferred, exitRequestMs, before, after
            }, new JsonSerializerOptions { WriteIndented = true });
        await pendingExit;

        async Task TrackNavigationAsync()
        {
            await window.NavigateAsync(ExplorerInterop.ComputerLocation);
            waitFinishedMs = Stopwatch.GetElapsedTime(start).TotalMilliseconds;
        }

        object Resources()
        {
            process.Refresh();
            return new
            {
                process.WorkingSet64, process.PrivateMemorySize64, process.HandleCount, Threads = process.Threads.Count,
                Gdi = Benchmark.GetGuiResources(process.Handle, 0), User = Benchmark.GetGuiResources(process.Handle, 1),
                window.ExplorerHosts
            };
        }
    }
}
