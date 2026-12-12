using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using LightExplorer.Infrastructure;
using Kind = LightExplorer.App.ShellFileOperation.Kind;

namespace LightExplorer.App;

internal static class Benchmark
{
    private sealed record Sample(string Metric, string Condition, double Value, string Unit);
    private sealed record Resources(long WorkingSet, long? PrivateWorkingSet, long PrivateBytes, long PeakWorkingSet,
        long GcLiveBytes, long GcHeapAtLastCollection,
        int Threads, int Handles, uint Gdi, uint User, int Watchers, double ProcessCpuSeconds,
        uint? SystemMemoryLoad, ulong? SystemAvailableBytes, long ManagedAllocatedBytes,
        long ManagedCommittedBytes, long ManagedFragmentedBytes, int Gen2Collections,
        long EstimatedTabCacheBytes, long EstimatedIconCacheBytes, double? SystemCpuPercent,
        VirtualCommit? CommittedAddressSpace);
    private sealed record Summary(string Metric, string Condition, string Unit, int N, double Min, double Median,
        double Mean, double P95, double Max);
    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    public static async Task RunAsync(MainWindow window, string root, string output, long started, string[] args)
    {
        using var process = Process.GetCurrentProcess();
        var samples = new List<Sample>();
        var resources = new List<(string Condition, double Seconds, Resources Metrics)>();
        var count = Option("iterations", 30, 1, 100);
        var scenario = args.FirstOrDefault(a => a.StartsWith("--scenario=", StringComparison.Ordinal))?[11..] ?? "standard";
        var modes = args.Contains("--no-virtualization") ? "none" : args.Contains("--standard-virtualization") ? "standard" : "recycling";
        var prep = args.FirstOrDefault(a => a.StartsWith("--prefetch=", StringComparison.Ordinal))?[11..] ?? "0.5";
        var skip = args.FirstOrDefault(a => a.StartsWith("--skip=", StringComparison.Ordinal))?[7..]
            .Split(',', StringSplitOptions.RemoveEmptyEntries).ToHashSet(StringComparer.Ordinal) ?? [];
        window.HybridCount = window.HybridCount == 0 ? 0 : Option("first-rows", 128, 1, 1024);
        window.HybridMilliseconds = Option("first-ms", 40, 1, 250);
        window.SetIconBudget(Option("icon-mib", 8, 2, 8));
        if (double.TryParse(prep, System.Globalization.CultureInfo.InvariantCulture, out var pages))
            VirtualizingPanel.SetCacheLength(window.FileList, new VirtualizationCacheLength(pages));
        if (skip.Contains("watch")) window.DisableWatch = true;
        if (!FixtureLocation.IsFixture(root)) throw new InvalidOperationException("Benchmark data must be an isolated fixture.");
        long? previousSystemTime = null;
        long previousIdle = 0;
        string Folder(int n) => Path.Combine(root, $"files-{n}");

        void Add(string metric, string condition, double value, string unit = "ms") => samples.Add(new(metric, condition, value, unit));
        void Snapshot(string condition)
        {
            process.Refresh();
            var memory = new ShellNative.SystemMemory { Length = (uint)Marshal.SizeOf<ShellNative.SystemMemory>() };
            var gotMemory = ShellNative.GlobalMemoryStatusEx(ref memory);
            var gc = GC.GetGCMemoryInfo();
            double? cpuPercent = null;
            if (GetSystemTimes(out var idle, out var kernel, out var user))
            {
                var total = kernel + user;
                if (previousSystemTime is { } previous && total > previous)
                    cpuPercent = Math.Clamp(100.0 * (1.0 - (double)(idle - previousIdle) / (total - previous)), 0, 100);
                previousSystemTime = total;
                previousIdle = idle;
            }
            resources.Add((condition, Stopwatch.GetElapsedTime(started).TotalSeconds,
                new Resources(process.WorkingSet64, PrivateWorkingSet(process.Handle), process.PrivateMemorySize64,
                    process.PeakWorkingSet64, GC.GetTotalMemory(false),
                    gc.HeapSizeBytes, process.Threads.Count, process.HandleCount,
                    GetGuiResources(process.Handle, 0), GetGuiResources(process.Handle, 1), window.MonitorCount,
                    process.TotalProcessorTime.TotalSeconds, gotMemory ? memory.Load : null,
                    gotMemory ? memory.Available : null, GC.GetTotalAllocatedBytes(), gc.TotalCommittedBytes,
                    gc.FragmentedBytes, GC.CollectionCount(2), window.RetainedTabBytes, window.RetainedIconBytes,
                    cpuPercent, args.Contains("--vm-scan") ? ScanVirtualCommit() : null)));
        }

        await window.InitialLoad.WaitAsync(TimeSpan.FromSeconds(30));
        await FrameAsync();
        if (window.Model.Rows.Length != 100) throw new InvalidOperationException("Startup fixture was not displayed.");
        Add("startup-to-frame-proxy", "100", Stopwatch.GetElapsedTime(started).TotalMilliseconds);
        Add("process-to-frame-proxy", "100", (DateTime.UtcNow - process.StartTime.ToUniversalTime()).TotalMilliseconds);
        foreach (var (phase, elapsed) in window.StartupPhases) Add("startup-phase", phase, elapsed);
        Snapshot("startup");

        if (scenario == "g1-load")
        {
            var loadMode = !window.Progressive ? "all" : window.HybridCount == 0 ? "progressive" : "hybrid";
            var sizes = new[] { 0, 10, 50, 100, 500, 1000, 10_000, 100_000 };
            var maxRows = Option("max-rows", 100_000, 100, 100_000);
            var conditions = sizes.Where(n => n <= maxRows && (n != 100_000 || args.Contains("--stress"))).ToArray();
            for (var iteration = 0; iteration < count; iteration++)
            {
                foreach (var n in conditions.Skip(iteration % conditions.Length).Concat(conditions.Take(iteration % conditions.Length)))
                {
                    if (n == 100_000 && iteration >= 3) continue;
                    await window.NavigateAsync(Folder(101));
                    var condition = $"{n}/{loadMode}";
                    var resets = window.RowResets;
                    await TimeLoadAsync(() => window.NavigateAsync(Folder(n)), condition);
                    if (window.Model.Rows.Length != n) throw new InvalidOperationException("Incorrect fixture row count.");
                    Add("row-resets", condition, window.RowResets - resets, "resets");
                    Snapshot(condition);
                    if (iteration == 0 && n is 10_000 or 100_000)
                    {
                        await ScrollAsync(condition, 60);
                        var sortedAt = Stopwatch.GetTimestamp();
                        await window.SortAsync("Size");
                        await FrameAsync();
                        Add("sort-to-frame-proxy", condition, Stopwatch.GetElapsedTime(sortedAt).TotalMilliseconds);
                    }
                }
            }
        }

        if (scenario == "g1-cache")
        {
            var cap = Option("cache-tabs", 3, 0, 3);
            var mib = Option("cache-mib", 20, 0, 20);
            window.SetCacheBudget(cap, mib);
            var tabs = new List<Core.TabState> { window.Model.Active! };
            foreach (var size in new[] { 1, 5, 10, 20, 30 })
            {
                while (tabs.Count < size)
                    tabs.Add(window.AddNewTab(Folder(101 + (tabs.Count - 1) % 9)));
                foreach (var tab in tabs) await window.SwitchAsync(tab);
                var condition = $"{size}/tabs-{cap}/mib-{mib}";
                if (size > 1)
                {
                    await window.SwitchAsync(tabs[1]);
                    for (var i = 0; i < count; i++)
                    {
                        var target = tabs[i % 2];
                        var start = Stopwatch.GetTimestamp();
                        var load = window.SwitchAsync(target);
                        if (i > 0 && cap > 0 && !window.LastSwitchCacheHit)
                            throw new InvalidOperationException("Alternating cached tabs lost an eligible snapshot.");
                        if (window.LastSwitchCacheHit)
                        {
                            await FrameAsync();
                            Add("cached-tab-to-frame-proxy", condition, Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                        }
                        await load;
                        if (window.Model.Active != target || window.Model.Rows.Length != 100 ||
                            window.Model.Rows.Any(row => row.Parent != target.Path))
                            throw new InvalidOperationException("Tab snapshot mismatch.");
                        Add("tab-to-complete", condition, Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                    }
                }
                await Task.Delay(350);
                Snapshot(condition);
                if (size == 5)
                {
                    var original = window.Model.Active!;
                    var selected = window.Model.Rows[30];
                    window.FileList.SelectedItem = selected;
                    window.FileScroll?.ScrollToVerticalOffset(420);
                    await FrameAsync();
                    var scrollOffset = window.FileScroll?.VerticalOffset ?? 0;
                    await window.SwitchAsync(tabs.First(tab => tab != original));
                    var otherSelectionClear = window.FileList.SelectedItems.Count == 0;
                    await window.SwitchAsync(original);
                    await FrameAsync();
                    var restored = otherSelectionClear && window.FileList.SelectedItem is Core.FileRow row &&
                        row.FullPath == selected.FullPath && Math.Abs((window.FileScroll?.VerticalOffset ?? 0) - scrollOffset) <= 1;
                    Add("tab-selection-and-scroll-restored", condition, restored ? 1 : 0, "bool");
                }
            }
        }

        if (scenario == "g1-recovery")
        {
            var normal = window.Model.Active!;
            var large = window.AddNewTab(Folder(100_000));
            await TimeLoadAsync(() => window.SwitchAsync(large), "100000");
            if (window.Model.Rows.Length != 100_000) throw new InvalidOperationException("Stress fixture missing.");
            await ScrollAsync("100000", 60);
            await window.SortAsync("Size");
            Snapshot("before-normal");
            await window.SwitchAsync(normal);
            await window.CloseAsync(large, confirm: false);
            Snapshot("large-tab-closed");
            var start = Stopwatch.GetTimestamp();
            do
            {
                await window.NavigateAsync(Folder(101));
                await window.NavigateAsync(Folder(100));
                await Task.Delay(TimeSpan.FromSeconds(5));
                Snapshot("recovery");
            } while (Stopwatch.GetElapsedTime(start).TotalSeconds < Option("seconds", 180, 5, 7200));
        }

        if (scenario == "g1-network")
        {
            var blocked = window.AddNewTab(Folder(101));
            window.SimulationDelay = 1500;
            window.SimulationFailure = true;
            var load = window.SwitchAsync(blocked);
            await Task.Delay(100);
            var start = Stopwatch.GetTimestamp();
            window.CancelReading();
            await load;
            Add("ui-cancel-return", "simulated", Stopwatch.GetElapsedTime(start).TotalMilliseconds);
            var elapsed = Stopwatch.GetTimestamp();
            window.SimulationDelay = 0;
            window.SimulationFailure = false;
            await window.CloseAsync(blocked, confirm: false);
            await window.NavigateAsync(Folder(100));
            Add("local-after-cancel", "simulated", Stopwatch.GetElapsedTime(elapsed).TotalMilliseconds);
            var io = Stopwatch.GetTimestamp();
            await window.Model.Reader.RunIoAsync(true, static () => true, CancellationToken.None);
            Add("remote-slot-release", "simulated/after-local", Stopwatch.GetElapsedTime(io).TotalMilliseconds);
            Add("generation-isolation", "simulated", window.Model.Rows.All(row => row.Parent == Folder(100)) ? 1 : 0, "bool");
        }

        if (scenario == "g1-safety")
        {
            await ExerciseTransfersAsync();
            var good = new ShellFileOperation.ItemResult(0, ShellFileOperation.ItemState.Completed, null);
            var skipped = new ShellFileOperation.ItemResult(0x00270005, ShellFileOperation.ItemState.Skipped, null);
            var failed = new ShellFileOperation.ItemResult(unchecked((int)0x80070005), ShellFileOperation.ItemState.Failed, null);
            VerifyResult(new(false, 0, [good, skipped], 2, 1), ShellFileOperation.Outcome.Partial);
            VerifyResult(new(false, 0, [skipped], 1, 0), ShellFileOperation.Outcome.Skipped);
            VerifyResult(new(true, 0, [good], 2, 1), ShellFileOperation.Outcome.Cancelled);
            VerifyResult(new(false, unchecked((int)0x800704C7), [good, failed], 2, 1), ShellFileOperation.Outcome.Cancelled);
            VerifyResult(new(false, 0, [good, good], 2, 0), ShellFileOperation.Outcome.Unknown);
            VerifyResult(new(false, 0, [failed], 1, 0), ShellFileOperation.Outcome.Failed);

            var closeFixture = Directory.CreateDirectory(Path.Combine(root, "close-" + Guid.NewGuid().ToString("N"))).FullName;
            if (!FixtureLocation.IsFixture(closeFixture)) throw new InvalidOperationException("Unsafe close test target.");
            var source = Path.Combine(closeFixture, "fixture.bin");
            await File.WriteAllBytesAsync(source, new byte[4 * 1024 * 1024]);
            var dest = Directory.CreateDirectory(Path.Combine(closeFixture, "target")).FullName;
            var hash = await HashAsync(source);
            var copy = window.OperateAsync(Kind.Copy, [source], dest);
            var pending = !copy.IsCompleted;
            if (pending) window.Close();
            var closeDeferred = pending && window.IsVisible && window.Model.Status.Contains("終了を待っています", StringComparison.Ordinal);
            var copied = await copy;
            Add("close-during-copy", "fixture",
                closeDeferred && copied && File.Exists(source) && await HashAsync(source) == hash &&
                await HashAsync(Path.Combine(dest, "fixture.bin")) == hash ? 1 : 0, "bool");

            void VerifyResult(ShellFileOperation.Result result, ShellFileOperation.Outcome expected) =>
                Add("synthetic-result-classifier", expected.ToString(), result.Status == expected ? 1 : 0, "bool");
        }

        if (scenario == "g1-regression")
        {
            if (!FixtureLocation.IsFixture(root)) throw new InvalidOperationException("Unsafe regression fixture.");
            var changes = Directory.CreateDirectory(Path.Combine(root, "watch-g1")).FullName;
            await window.NavigateAsync(changes);
            await Task.Run(() =>
            {
                for (var i = 0; i < 650; i++)
                    using (File.Open(Path.Combine(changes, $"通知-{i}.txt"), FileMode.CreateNew)) { }
            });
            await UntilAsync(() => window.Model.Rows.Length == 650);
            Add("watch-burst-reconciled", "650", window.Model.Rows.All(row => row.Parent == changes) ? 1 : 0, "bool");
            var hidden = Path.Combine(changes, "隠し.txt");
            await File.WriteAllTextAsync(hidden, "G1");
            File.SetAttributes(hidden, FileAttributes.Hidden);
            await window.NavigateAsync(changes);
            var absent = !window.Model.Rows.Any(row => row.Name == "隠し.txt");
            window.Model.ShowHidden = true;
            await window.NavigateAsync(changes);
            Add("hidden-reload-filter", "fixture", absent &&
                window.Model.Rows.Count(row => row.Name == "隠し.txt") == 1 ? 1 : 0, "bool");
            if (args.Contains("--stress"))
            {
                await window.NavigateAsync(Folder(100_000));
                await TimeLoadAsync(() => window.SearchAsync("ITEM-"), "search-cap");
                Add("search-cap-count", "fixture", window.Model.Rows.Length, "rows");
                Add("search-cap-reported", "fixture", window.Model.Rows.Length == 20_000 &&
                    window.Model.Status.Contains("上限", StringComparison.Ordinal) ? 1 : 0, "bool");
            }
        }

        if (scenario == "g1-layout")
        {
            const double minimumListHeight = 160;
            var grid = (Grid)window.Content;
            var strip = window.TabStrip;
            var hwnd = ((System.Windows.Interop.HwndSource)PresentationSource.FromVisual(window)).Handle;
            var defaultTemplate = strip.Template;
            var defaultStyle = strip.ItemContainerStyle;
            var compact = new Style(typeof(ListBoxItem), defaultStyle);
            compact.Setters.Add(new Setter(FrameworkElement.WidthProperty, 116d));
            compact.Setters.Add(new Setter(FrameworkElement.HeightProperty, 30d));
            var scroll = new FrameworkElementFactory(typeof(ScrollViewer));
            scroll.SetValue(ScrollViewer.HorizontalScrollBarVisibilityProperty, ScrollBarVisibility.Disabled);
            scroll.SetValue(ScrollViewer.VerticalScrollBarVisibilityProperty, ScrollBarVisibility.Auto);
            scroll.AppendChild(new FrameworkElementFactory(typeof(ItemsPresenter)));
            var scrolledTemplate = new ControlTemplate(typeof(ListBox)) { VisualTree = scroll };
            var tabs = new List<Core.TabState> { window.Model.Active! };
            foreach (var size in new[] { 1, 5, 10, 20, 30, 50 })
            {
                while (tabs.Count < size) tabs.Add(window.AddNewTab(Folder(100)));
                foreach (var (width, height) in new[] { (1120, 740), (640, 740), (640, 480) })
                foreach (var mode in new[] { "current", "vertical-overflow", "minimum-height", "compact" })
                {
                    window.MinHeight = 440;
                    window.Width = width;
                    window.Height = height;
                    strip.MaxHeight = double.PositiveInfinity;
                    strip.Template = defaultTemplate;
                    strip.ItemContainerStyle = mode == "compact" ? compact : defaultStyle;
                    window.UpdateLayout();
                    if (!GetClientRect(hwnd, out var client))
                        throw new InvalidOperationException("Unable to measure the client area.");
                    var clientHeight = (client.Bottom - client.Top) / VisualTreeHelper.GetDpi(window).DpiScaleY;
                    var barsHeight = grid.RowDefinitions[1].ActualHeight + grid.RowDefinitions[3].ActualHeight;
                    if (mode == "vertical-overflow" && window.FileList.ActualHeight < minimumListHeight)
                    {
                        var available = clientHeight - barsHeight - strip.Margin.Top - strip.Margin.Bottom;
                        strip.MaxHeight = Math.Max(36, Math.Floor(available - minimumListHeight));
                        strip.Template = scrolledTemplate;
                    }
                    if (mode == "minimum-height" && window.FileList.ActualHeight < minimumListHeight)
                    {
                        var requested = Math.Ceiling(window.ActualHeight - clientHeight + barsHeight +
                            grid.RowDefinitions[0].ActualHeight + minimumListHeight);
                        window.MinHeight = Math.Min(SystemParameters.WorkArea.Height, requested);
                        window.Height = Math.Max(height, window.MinHeight);
                    }
                    window.UpdateLayout();
                    var condition = $"{size}/{width}x{height}/{mode}";
                    Add("list-height", condition, window.FileList.ActualHeight, "DIP");
                    Add("window-actual-height", condition, window.ActualHeight, "DIP");
                    Add("tab-rows", condition, Positions().Select(p => p.Y).Distinct().Count(), "rows");
                    var viewer = MainWindow.Descendant<ScrollViewer>(strip);
                    Add("tab-scroll-extent", condition, viewer?.ScrollableHeight ?? 0, "DIP");
                    if (viewer is { ScrollableHeight: > 0 } &&
                        strip.ItemContainerGenerator.ContainerFromIndex(size - 1) is ListBoxItem last &&
                        MainWindow.Descendant<Button>(last) is { } close)
                    {
                        await window.SwitchAsync(tabs[^1]);
                        last.BringIntoView();
                        window.UpdateLayout();
                        var center = close.TranslatePoint(new Point(close.ActualWidth / 2, close.ActualHeight / 2), viewer);
                        Add("tab-last-close-visible", condition, center.Y >= 0 && center.Y < viewer.ViewportHeight ? 1 : 0, "bool");
                        await window.SwitchAsync(tabs[0]);
                    }
                }
            }
            strip.Template = defaultTemplate;
            strip.ItemContainerStyle = defaultStyle;
            strip.MaxHeight = double.PositiveInfinity;
        }

        if (scenario == "standard" || scenario == "matrix")
        {
            if (args.Contains("--no-icons")) window.UseIcons = false;
            VirtualizingPanel.SetIsVirtualizing(window.FileList, modes != "none");
            VirtualizingPanel.SetVirtualizationMode(window.FileList,
                modes == "recycling" ? VirtualizationMode.Recycling : VirtualizationMode.Standard);
            // Virtualization mode is initialized on measure. Force a new items host before the test.
            window.FileList.ItemsPanel = new ItemsPanelTemplate(
                new FrameworkElementFactory(modes == "none" ? typeof(StackPanel) : typeof(VirtualizingStackPanel)));

            if (scenario == "standard")
                foreach (var progressive in new[] { true, false })
                {
                    window.Progressive = progressive;
                    var loadMode = !progressive ? "all" : window.HybridCount == 0 ? "progressive" : "hybrid";
                    foreach (var n in new[] { 100, 10_000 })
                    for (var iteration = 0; iteration < count; iteration++)
                    {
                        await window.NavigateAsync(Folder(101));
                        await TimeLoadAsync(() => window.NavigateAsync(Folder(n)), $"{n}/{loadMode}");
                    }
                }
            window.Progressive = true;
            var sizes = args.Contains("--stress") ? new[] { 100, 1_000, 10_000, 100_000 } : [100, 1_000, 10_000];
            foreach (var n in sizes.Where(n => n <= Option("max-rows", 100_000, 100, 100_000) && Directory.Exists(Folder(n))))
            {
                var condition = $"{n}/{modes}/{(window.UseIcons ? "icons" : "no-icons")}";
                await TimeLoadAsync(() => window.NavigateAsync(Folder(n)), condition);
                await Task.Delay(120);
                if (window.Model.Rows.Length != n) throw new InvalidOperationException("Incorrect fixture row count.");
                Add("containers", condition, CountVisuals<ListViewItem>(window.FileList), "items");
                Add("virtualizing-panel", condition,
                    MainWindow.Descendant<VirtualizingStackPanel>(window.FileList) is not null ? 1 : 0, "bool");
                Snapshot("list/" + condition);
                await ScrollAsync(condition, n == 100_000 ? 60 : 90);
                for (var i = 0; i < Math.Min(count, n == 100_000 ? 3 : 10); i++)
                {
                    var tick = Stopwatch.GetTimestamp();
                    await window.SortAsync(i % 2 == 0 ? "Size" : "Modified");
                    await FrameAsync();
                    Add("sort-to-frame-proxy", condition, Stopwatch.GetElapsedTime(tick).TotalMilliseconds);
                }
                if (scenario == "matrix") Save();
            }
        }

        if (scenario == "standard" || scenario == "tabs")
        {
            await window.NavigateAsync(Folder(100));
            var tabs = new List<Core.TabState> { window.Model.Active! };
            foreach (var size in new[] { 1, 5, 10, 20, 30, 50 })
            {
                while (tabs.Count < size)
                {
                    var start = Stopwatch.GetTimestamp();
                    var tab = window.AddNewTab(Folder(101 + (tabs.Count - 1) % 9));
                    tabs.Add(tab);
                    Add("tab-add-model", size.ToString(), Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                }
                if (size <= 10) foreach (var tab in tabs) await window.SwitchAsync(tab);
                await FrameAsync();
                Snapshot($"tabs/{size}");
                foreach (var width in new[] { 1120, 640 })
                {
                    window.Width = width;
                    window.UpdateLayout();
                    var before = Positions();
                    await window.SwitchAsync(tabs.FirstOrDefault(tab => tab != window.Model.Active) ?? tabs[0]);
                    window.UpdateLayout();
                    var after = Positions();
                    Add("tab-rows", $"{size}/{width}", before.Select(p => p.Y).Distinct().Count(), "rows");
                    Add("tab-layout-stable", $"{size}/{width}", before.SequenceEqual(after) ? 1 : 0, "bool");
                    Add("list-height", $"{size}/{width}", window.FileList.ActualHeight, "DIP");
                    Add("tab-containers", $"{size}/{width}", before.Length, "items");
                }
            }
            window.Width = 1120;
            window.Reorder(tabs[^1], tabs[0], false);
            Add("tab-reorder", "last-to-first", ReferenceEquals(window.Model.Tabs[0], tabs[^1]) ? 1 : 0, "bool");
            foreach (var tab in tabs.Skip(10))
            {
                var tick = Stopwatch.GetTimestamp();
                await window.CloseAsync(tab, false);
                Add("tab-close", "50-to-10", Stopwatch.GetElapsedTime(tick).TotalMilliseconds);
            }
            foreach (var mode in Enum.GetValues<MainWindow.TabCacheMode>())
            {
                window.CachePolicy = mode;
                await window.SwitchAsync(tabs[0]);
                await window.SwitchAsync(tabs[1]);
                for (var i = 0; i < count; i++)
                {
                    var target = tabs[i % 2];
                    var tick = Stopwatch.GetTimestamp();
                    Task load = window.SwitchAsync(target);
                    var cacheHit = window.LastSwitchCacheHit;
                    await FrameAsync();
                    if (cacheHit) Add("cached-tab-to-frame-proxy", mode.ToString(), Stopwatch.GetElapsedTime(tick).TotalMilliseconds);
                    await load;
                    Add("tab-to-complete", mode.ToString(), Stopwatch.GetElapsedTime(tick).TotalMilliseconds);
                }
                await Task.Delay(350);
                Snapshot("10-tabs/" + mode);
            }

            await TimeLoadAsync(() => window.NavigateAsync(Path.Combine(root, "search")), "search-fixture");
            await TimeLoadAsync(() => window.SearchAsync("*.txt"), "search/*.txt");
            if (!window.Model.Rows.Any(row => row.Name.Contains("日本語", StringComparison.Ordinal)))
                throw new InvalidOperationException("Japanese fixture did not match.");
            await window.NavigateAsync(Folder(100));
            var blocked = tabs.First(tab => tab != window.Model.Active);
            window.SimulationDelay = 1500;
            window.SimulationFailure = true;
            var delayed = window.SwitchAsync(blocked);
            await Task.Delay(70);
            var latency = Stopwatch.GetTimestamp();
            window.SimulationDelay = 0;
            window.SimulationFailure = false;
            var local = tabs.First(tab => tab != blocked);
            await window.SwitchAsync(local);
            await FrameAsync();
            Add("simulated-smb/local-switch", "1500ms", Stopwatch.GetElapsedTime(latency).TotalMilliseconds);
            await delayed;
            Add("generation-isolation", "simulated-smb/cancelled", window.Model.Active == local &&
                window.Model.Rows.All(row => row.Parent == local.Path) ? 1 : 0, "bool");
            window.SimulationFailure = true;
            await window.SwitchAsync(blocked);
            Add("simulated-error", "connection", window.Model.Status.Contains("接続エラー", StringComparison.Ordinal) ? 1 : 0, "bool");
            window.SimulationFailure = false;
            await window.SwitchAsync(local);

            if (scenario == "standard")
            {
                await ExerciseShellAndWatchAsync();
                if (args.Contains("--idle"))
                {
                    await Task.Delay(1000);
                    Snapshot("idle-start");
                    var cpu = process.TotalProcessorTime;
                    var elapsed = Stopwatch.GetTimestamp();
                    await Task.Delay(TimeSpan.FromSeconds(60));
                    process.Refresh();
                    Add("cpu", "idle-60s", 100 * (process.TotalProcessorTime - cpu).TotalSeconds /
                        Stopwatch.GetElapsedTime(elapsed).TotalSeconds / Environment.ProcessorCount, "percent");
                    Snapshot("idle-end");
                }
            }
        }

        if (scenario == "soak")
        {
            var seconds = Option("seconds", 1800, 5, 7200);
            var noShell = args.Contains("--without-shell");
            var shellOnly = args.Contains("--shell-only");
            var end = TimeSpan.FromSeconds(seconds);
            var clock = Stopwatch.GetTimestamp();
            var iteration = 0;
            var shellTarget = Path.Combine(root, "ops", "source");
            var original = Path.Combine(shellTarget, "soak-" + Guid.NewGuid().ToString("N") + ".txt");
            var alternate = original + ".renamed";
            if (shellOnly)
            {
                if (!FixtureLocation.IsFixture(shellTarget)) throw new InvalidOperationException("Unsafe Shell test target.");
                await File.WriteAllTextAsync(original, "isolated");
            }
            Snapshot("soak-start");
            var initialGdi = resources[^1].Metrics.Gdi;
            var reusableTab = !shellOnly && skip.Contains("tabs") && !skip.Contains("switch")
                ? window.AddNewTab(Folder(1000)) : null;
            do
            {
                if (shellOnly)
                {
                    var from = File.Exists(original) ? original : alternate;
                    var to = from == original ? alternate : original;
                    var renamed = await window.OperateAsync(Kind.Rename, [from], "", Path.GetFileName(to));
                    RecordShell("rename", renamed, File.Exists(to) && !File.Exists(from));
                }
                else
                {
                    var current = window.Model.Active!;
                    var tab = skip.Contains("tabs") ? reusableTab : window.AddNewTab(Folder(1000));
                    if (tab is not null && !skip.Contains("switch")) await window.SwitchAsync(tab);
                    if (!skip.Contains("scroll"))
                    {
                        window.FileScroll?.ScrollToVerticalOffset(iteration % 2 == 0 ? 180 : 1200);
                        await FrameAsync();
                    }
                    if (!skip.Contains("sort")) await window.SortAsync("Modified");
                    if (!skip.Contains("navigate")) await window.NavigateAsync(Path.Combine(root, "search"));
                    if (!skip.Contains("search"))
                    {
                        var search = window.SearchAsync("*.txt");
                        window.CancelReading();
                        await search;
                    }
                    if (tab is not null && !skip.Contains("tabs")) await window.CloseAsync(tab, false);
                    else if (reusableTab is not null) await window.SwitchAsync(current);
                    if (window.Model.Active != current) throw new InvalidOperationException("Wrong tab after closing.");
                    if (!args.Contains("--keep-size") && !skip.Contains("resize")) window.Width = iteration % 2 == 0 ? 740 : 1120;
                    if (!skip.Contains("watch") && !skip.Contains("navigate"))
                        await ExerciseShellAndWatchAsync(noShell || skip.Contains("rename"));
                    else if (!noShell && !skip.Contains("rename"))
                        await ExerciseTransfersAsync(renameOnly: true);
                    if (!noShell && args.Contains("--with-transfers") && iteration % 10 == 0)
                        await ExerciseTransfersAsync();
                }
                iteration++;
                Snapshot("soak");
                if (iteration == 1 || iteration % 10 == 0) Save();
                var metrics = resources[^1].Metrics;
                if (metrics.WorkingSet >= 600L * 1024 * 1024 || metrics.Gdi >= initialGdi + 100)
                {
                    Add("soak-resource-guard", "600 MiB Working Set or 100 additional GDI objects", 1, "bool");
                    break;
                }
                await Task.Delay(shellOnly ? 500 : 900);
            } while (Stopwatch.GetElapsedTime(clock) < end);
            Add("soak-iterations", $"{seconds}s/{(shellOnly ? "shell-only" : noShell ? "without-shell" : "mixed")}", iteration, "iterations");
            Add("soak-actual-seconds", "wall", Stopwatch.GetElapsedTime(clock).TotalSeconds, "s");
            Add("soak-shell-errors", "fixture", samples.Count(s => s.Metric.StartsWith("shell-", StringComparison.Ordinal) &&
                s.Condition == "fixture" && s.Unit == "bool" && s.Value == 0 && !s.Metric.StartsWith("shell-file-state")), "errors");
            Snapshot("soak-end");
        }

        if (scenario == "shell")
        {
            await ExerciseShellAndWatchAsync();
            if (System.Windows.PresentationSource.FromVisual(window) is not System.Windows.Interop.HwndSource owner)
                throw new InvalidOperationException("Missing Shell menu owner.");
            var folder = Folder(100);
            var searchRoot = Path.Combine(root, "search");
            ProbeMenu("file", folder, [Path.Combine(folder, "item-0.txt")]);
            ProbeMenu("folder", searchRoot, [Path.Combine(searchRoot, "階層-1")]);
            ProbeMenu("multiple", folder, [Path.Combine(folder, "item-0.txt"), Path.Combine(folder, "item-1.csv")]);
            ProbeMenu("background", folder, []);

            void ProbeMenu(string condition, string parent, string[] paths)
            {
                if (!FixtureLocation.IsFixture(parent) || paths.Any(path => !FixtureLocation.IsFixture(path)))
                    throw new InvalidOperationException("Unsafe Shell menu target.");
                try { Add("shell-menu-commands", condition, ShellMenu.Show(owner, parent, paths, 0, 0, display: false), "command IDs"); }
                catch (Exception ex) when (ex is COMException or InvalidCastException or System.ComponentModel.Win32Exception)
                { Add("shell-menu-hresult", $"{condition}/0x{ex.HResult:X8}", (uint)ex.HResult, "HRESULT"); }
            }
        }

        if (scenario == "tree")
        {
            if (MainWindow.Descendant<NativeTree>(window) is { } native)
                Add("native-tree-hresult", "shell", native.Result, "HRESULT");
            else
            {
                var node = TreeNode.Folder("検証フォルダー", Path.Combine(root, "search"));
                window.Model.Roots.Insert(0, node);
                await FrameAsync();
                var start = Stopwatch.GetTimestamp();
                node.Expanded = true;
                await UntilAsync(() => node.Loaded);
                await FrameAsync();
                Add("tree-expand-to-frame-proxy", "fixture", Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                node.Expanded = false;
            }
            Snapshot("tree");
        }

        Add("icon-requests", scenario, window.IconMetrics.Requests, "requests");
        Add("icon-hits", scenario, window.IconMetrics.Hits, "requests");
        Add("icon-loads", scenario, window.IconMetrics.Loads, "requests");
        Add("icon-load-and-wait-sum", scenario, window.IconMetrics.Milliseconds);
        Add("pressure-transitions", scenario, window.PressureChanges, "changes");
        if (args.Contains("--capture"))
        {
            await FrameAsync();
            CaptureTree(window, output + ".png");
        }
        Save();

        int Option(string name, int fallback, int min, int max)
        {
            var prefix = "--" + name + "=";
            var arg = args.FirstOrDefault(a => a.StartsWith(prefix, StringComparison.Ordinal));
            return arg is not null && int.TryParse(arg.AsSpan(prefix.Length), out var number) ? Math.Clamp(number, min, max) : fallback;
        }

        Point[] Positions() => window.Model.Tabs.Select(tab =>
            window.TabStrip.ItemContainerGenerator.ContainerFromItem(tab) is ListBoxItem container
                ? container.TranslatePoint(new Point(0, 0), window.TabStrip) : new Point(-1, -1)).ToArray();

        async Task ExerciseShellAndWatchAsync(bool withoutShell = false)
        {
            await window.NavigateAsync(Folder(100));
            var path = Path.Combine(Folder(100), "watch-" + Guid.NewGuid().ToString("N") + ".tmp");
            var moved = path + ".renamed";
            if (!FixtureLocation.IsFixture(Folder(100))) throw new InvalidOperationException("Unsafe write target.");
            var tick = Stopwatch.GetTimestamp();
            await File.WriteAllTextAsync(path, "poc");
            await UntilAsync(() => Has(path));
            Add("watch-create", "local", Stopwatch.GetElapsedTime(tick).TotalMilliseconds);
            if (withoutShell) File.Move(path, moved);
            else
            {
                var complete = await window.OperateAsync(Kind.Rename, [path], "", Path.GetFileName(moved));
                RecordShell("rename", complete, File.Exists(moved) && !File.Exists(path));
            }
            await UntilAsync(() => Has(moved) || Has(path));
            var existing = File.Exists(moved) ? moved : path;
            await File.AppendAllTextAsync(existing, "-modified");
            await UntilAsync(() => window.Model.Rows.Any(row => row.FullPath == existing && row.Size == 12));
            File.Delete(existing);
            await UntilAsync(() => !Has(existing) && !Has(path));
            // Replay the same fallback path as an OS overflow without forcing Kernel buffer loss.
            window.SimulateWatchOverflow();
            await Task.Delay(450);
            Add("watch-baseline", "after-overflow-injection", window.Model.Rows.Length == 100 ? 1 : 0, "bool");

            if (scenario != "soak")
            {
                var ops = Path.Combine(root, "ops");
                var source = Path.Combine(ops, "source");
                var destination = Path.Combine(ops, "destination");
                var name = "shell-" + Guid.NewGuid().ToString("N");
                var created = await window.OperateAsync(Kind.NewFolder, [], ops, name);
                RecordShell("new-folder", created, Directory.Exists(Path.Combine(ops, name)));
                var dummy = Path.Combine(source, name + ".txt");
                await File.WriteAllTextAsync(dummy, "poc");
                var copied = await window.OperateAsync(Kind.Copy, [dummy], destination);
                var copy = Path.Combine(destination, Path.GetFileName(dummy));
                RecordShell("copy", copied, File.Exists(dummy) && File.Exists(copy));
                var movedOk = await window.OperateAsync(Kind.Move, [copy], Path.Combine(ops, name));
                RecordShell("move", movedOk, !File.Exists(copy) && File.Exists(Path.Combine(ops, name, Path.GetFileName(dummy))));
            }
        }

        async Task ExerciseTransfersAsync(bool renameOnly = false)
        {
            var ops = Path.Combine(root, "ops");
            var valid = await Task.Run(() => FixtureLocation.IsFixture(ops));
            if (!valid) throw new InvalidOperationException("Unsafe transfer fixture.");
            var scratch = Path.Combine(ops, "g1-" + Guid.NewGuid().ToString("N"));
            var source = Directory.CreateDirectory(Path.Combine(scratch, "source")).FullName;
            var target = Directory.CreateDirectory(Path.Combine(scratch, "target")).FullName;
            var nested = Directory.CreateDirectory(Path.Combine(source, "子")).FullName;
            var a = Path.Combine(source, "日本語.txt");
            var b = Path.Combine(source, "B.txt");
            var c = Path.Combine(nested, "C.txt");
            await File.WriteAllTextAsync(a, "G1 source A");
            await File.WriteAllTextAsync(b, "G1 source B");
            await File.WriteAllTextAsync(c, "G1 nested C");
            var hashA = await HashAsync(a);
            var hashB = await HashAsync(b);
            var hashC = await HashAsync(c);
            if (!renameOnly && !skip.Contains("copy") && args.Contains("--final-transfers"))
            {
                var single = Directory.CreateDirectory(Path.Combine(scratch, "single")).FullName;
                var copied = await window.OperateAsync(Kind.Copy, [a], single);
                RecordShell("copy-single", copied, File.Exists(a) && await HashAsync(a) == hashA &&
                    Directory.GetFileSystemEntries(single).Length == 1 &&
                    await HashAsync(Path.Combine(single, "日本語.txt")) == hashA);
            }
            if (!renameOnly && !skip.Contains("copy"))
            {
                var copied = await window.OperateAsync(Kind.Copy, [a, b, nested], target);
                RecordShell("copy-multiple-and-folder", copied, File.Exists(a) && File.Exists(b) && File.Exists(c) &&
                    Directory.GetFileSystemEntries(target).Length == 3 &&
                    await HashAsync(Path.Combine(target, "日本語.txt")) == hashA &&
                    await HashAsync(Path.Combine(target, "B.txt")) == hashB &&
                    await HashAsync(Path.Combine(target, "子", "C.txt")) == hashC);
            }
            if (!renameOnly && !skip.Contains("move"))
            {
                var destination = Directory.CreateDirectory(Path.Combine(scratch, "move")).FullName;
                var moved = await window.OperateAsync(Kind.Move, [a, nested], destination);
                RecordShell("move-file-and-folder", moved, !File.Exists(a) && !Directory.Exists(nested) &&
                    Directory.GetFileSystemEntries(destination).Length == 2 &&
                    await HashAsync(Path.Combine(destination, "日本語.txt")) == hashA &&
                    await HashAsync(Path.Combine(destination, "子", "C.txt")) == hashC);
            }
            if (!skip.Contains("rename"))
            {
                var renamed = await window.OperateAsync(Kind.Rename, [b], "", "renamed.txt");
                RecordShell("verified-rename", renamed, !File.Exists(b) && await HashAsync(Path.Combine(source, "renamed.txt")) == hashB);
                b = Path.Combine(source, "renamed.txt");
            }
            if (scenario == "g1-safety")
            {
                var missing = Path.Combine(scratch, "missing");
                var copied = await window.OperateAsync(Kind.Copy, [b], missing);
                Add("destination-missing-rejected", "fixture",
                    !copied && !Path.Exists(missing) && await HashAsync(b) == hashB ? 1 : 0, "bool");
                var overlapping = await window.OperateAsync(Kind.Move, [source], source);
                Add("overlapping-move-rejected", "fixture",
                    !overlapping && await HashAsync(b) == hashB ? 1 : 0, "bool");
                var badName = await window.OperateAsync(Kind.Rename, [b], "", "CON.txt");
                Add("reserved-name-rejected", "fixture", !badName && await HashAsync(b) == hashB ? 1 : 0, "bool");
            }
        }

        static async Task<string?> HashAsync(string path)
        {
            try
            {
                await using var stream = File.OpenRead(path);
                return Convert.ToHexString(await SHA256.HashDataAsync(stream));
            }
            catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return null; }
        }

        void RecordShell(string kind, bool reported, bool observed)
        {
            Add("shell-" + kind, "fixture", reported && observed ? 1 : 0, "bool");
            Add("shell-file-state-" + kind, "fixture", observed ? 1 : 0, "bool");
            Add("shell-finish-" + kind, $"0x{window.LastShellHResult:X8}", (uint)window.LastShellHResult, "HRESULT");
            Add("shell-outcome-" + kind, window.LastShellOutcome.ToString(), 1, "operations");
            foreach (var item in window.LastShellItems)
                Add("shell-item-" + kind, $"0x{item:X8}", (uint)item, "HRESULT");
        }

        bool Has(string path) => window.Model.Rows.Any(row => row.FullPath == path);

        void Save()
        {
            process.Refresh();
            var summaries = samples.GroupBy(s => new { s.Metric, s.Condition, s.Unit }).Select(g =>
            {
                var sorted = g.Select(s => s.Value).Order().ToArray();
                var middle = (sorted[(sorted.Length - 1) / 2] + sorted[sorted.Length / 2]) / 2;
                return new Summary(g.Key.Metric, g.Key.Condition, g.Key.Unit, sorted.Length, sorted[0], middle,
                    sorted.Average(), sorted[(int)Math.Ceiling(sorted.Length * .95) - 1], sorted[^1]);
            });
            var dpi = VisualTreeHelper.GetDpi(window);
            var snapshot = new
            {
                environment = new
                {
                    OS = Environment.OSVersion.VersionString, Runtime = RuntimeInformation.FrameworkDescription,
                    Arch = RuntimeInformation.ProcessArchitecture.ToString(), Environment.ProcessorCount,
                    WidthDip = SystemParameters.PrimaryScreenWidth, HeightDip = SystemParameters.PrimaryScreenHeight,
                    dpi.PixelsPerInchX, dpi.PixelsPerInchY, RefreshHz = RefreshRate(),
                    RamKiB = GetPhysicallyInstalledSystemMemory(out var ram) ? (ulong?)ram : null,
                    Debugger = Debugger.IsAttached, RenderTier = RenderCapability.Tier >> 16,
                    Modes = modes, Scenario = scenario, Iterations = count, Prefetch = prep,
                    window.HybridCount, window.HybridMilliseconds, StepsSkipped = skip
                },
                summaries, samples,
                resources = resources.Select(item => new { item.Condition, item.Seconds, item.Metrics })
            };
            File.WriteAllText(output + ".tmp", JsonSerializer.Serialize(snapshot, Json));
            File.Move(output + ".tmp", output, overwrite: true);
        }

        async Task TimeLoadAsync(Func<Task> operation, string condition)
        {
            var start = Stopwatch.GetTimestamp();
            var cpu = process.TotalProcessorTime;
            Task? first = null;
            window.LoadEvent = name =>
            {
                Add("ui-" + name, condition, Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                if (name == "first") first = ObserveAsync();
            };
            try
            {
                await operation();
                await FrameAsync();
                Add("complete-to-frame-proxy", condition, Stopwatch.GetElapsedTime(start).TotalMilliseconds);
                process.Refresh();
                Add("load-cpu-ms", condition, (process.TotalProcessorTime - cpu).TotalMilliseconds);
                if (first is not null) await first;
            }
            finally { window.LoadEvent = null; }

            async Task ObserveAsync()
            {
                await FrameAsync();
                Add("first-to-frame-proxy", condition, Stopwatch.GetElapsedTime(start).TotalMilliseconds);
            }
        }

        async Task ScrollAsync(string condition, int frames)
        {
            var scroll = window.FileScroll ?? throw new InvalidOperationException("Missing scroll host.");
            var cpu = process.TotalProcessorTime;
            var start = Stopwatch.GetTimestamp();
            var prior = await FrameAsync();
            for (var i = 0; i < frames; i++)
            {
                var step = Stopwatch.GetTimestamp();
                var limit = scroll.ScrollableHeight;
                scroll.ScrollToVerticalOffset(limit * ((i % 45) / 44.0));
                var now = await FrameAsync();
                Add("scroll-frame-callback", condition, (now - prior).TotalMilliseconds);
                Add("scroll-jump-to-callback-wall", condition, Stopwatch.GetElapsedTime(step).TotalMilliseconds);
                prior = now;
            }
            process.Refresh();
            Add("scroll-cpu", condition, 100 * (process.TotalProcessorTime - cpu).TotalSeconds /
                Stopwatch.GetElapsedTime(start).TotalSeconds / Environment.ProcessorCount, "percent");
            Snapshot("scroll/" + condition);
            if (modes == "none") return;
            scroll.ScrollToTop();
            prior = await FrameAsync();
            for (var i = 0; i < frames; i++)
            {
                var step = Stopwatch.GetTimestamp();
                scroll.ScrollToVerticalOffset((i * 14.0) % Math.Max(1, scroll.ScrollableHeight));
                var now = await FrameAsync();
                Add("scroll-steady-frame-callback", condition, (now - prior).TotalMilliseconds);
                Add("scroll-steady-to-callback-wall", condition, Stopwatch.GetElapsedTime(step).TotalMilliseconds);
                prior = now;
            }
            if (window.Model.Rows.Length < 10_000) return;
            for (var i = 0; i < 20; i++)
            {
                var step = Stopwatch.GetTimestamp();
                if (i % 2 == 0) scroll.ScrollToBottom();
                else scroll.ScrollToTop();
                await FrameAsync();
                Add("scroll-end-to-end-wall", condition, Stopwatch.GetElapsedTime(step).TotalMilliseconds);
            }
        }
    }

    private static void CaptureTree(MainWindow window, string output)
    {
        if (!window.Tree.IsVisible) return;
        var dpi = VisualTreeHelper.GetDpi(window.Tree);
        var width = Math.Max(1, (int)Math.Ceiling(window.Tree.ActualWidth * dpi.DpiScaleX));
        var height = Math.Max(1, (int)Math.Ceiling(window.Tree.ActualHeight * dpi.DpiScaleY));
        var image = new System.Windows.Media.Imaging.RenderTargetBitmap(width, height, dpi.PixelsPerInchX,
            dpi.PixelsPerInchY, PixelFormats.Pbgra32);
        var drawing = new DrawingVisual();
        using (var context = drawing.RenderOpen())
        {
            var bounds = new Rect(0, 0, window.Tree.ActualWidth, window.Tree.ActualHeight);
            context.DrawRectangle((Brush)window.FindResource("Chrome"), null, bounds);
            context.DrawRectangle(new VisualBrush(window.Tree), null, bounds);
        }
        image.Render(drawing);
        var png = new System.Windows.Media.Imaging.PngBitmapEncoder();
        png.Frames.Add(System.Windows.Media.Imaging.BitmapFrame.Create(image));
        using var file = File.Open(output, FileMode.CreateNew);
        png.Save(file);
    }

    private static int CountVisuals<T>(DependencyObject parent) where T : DependencyObject
    {
        var count = parent is T ? 1 : 0;
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
            count += CountVisuals<T>(VisualTreeHelper.GetChild(parent, i));
        return count;
    }

    private static async Task UntilAsync(Func<bool> condition)
    {
        var start = Stopwatch.GetTimestamp();
        while (!condition())
        {
            if (Stopwatch.GetElapsedTime(start) > TimeSpan.FromSeconds(8)) throw new TimeoutException("UI state not observed.");
            await Task.Delay(40);
        }
    }

    private static async Task<TimeSpan> FrameAsync()
    {
        await Dispatcher.Yield(DispatcherPriority.Loaded);
        var next = new TaskCompletionSource<TimeSpan>(TaskCreationOptions.RunContinuationsAsynchronously);
        void OnFrame(object? sender, EventArgs e)
        {
            if (e is RenderingEventArgs frame) next.TrySetResult(frame.RenderingTime);
        }
        CompositionTarget.Rendering += OnFrame;
        try { return await next.Task.WaitAsync(TimeSpan.FromSeconds(15)); }
        finally { CompositionTarget.Rendering -= OnFrame; }
    }

    [DllImport("user32.dll", ExactSpelling = true)] internal static extern uint GetGuiResources(nint process, uint flags);
    [StructLayout(LayoutKind.Sequential)]
    private struct ClientRect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool GetClientRect(nint window, out ClientRect rect);
    [DllImport("gdi32.dll", ExactSpelling = true)] private static extern int GetDeviceCaps(nint dc, int index);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern nint GetDC(nint hwnd);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern int ReleaseDC(nint hwnd, nint dc);
    [DllImport("kernel32.dll", ExactSpelling = true)] private static extern bool GetPhysicallyInstalledSystemMemory(out ulong kib);
    [DllImport("kernel32.dll", ExactSpelling = true)] private static extern bool GetSystemTimes(out long idle, out long kernel, out long user);
    [DllImport("kernel32.dll", ExactSpelling = true)] private static extern nuint VirtualQuery(nuint address,
        out MemoryRegion info, nuint length);

    [StructLayout(LayoutKind.Sequential)]
    private struct MemoryRegion
    {
        public nuint BaseAddress, AllocationBase;
        public uint AllocationProtect;
        public ushort PartitionId;
        public nuint RegionSize;
        public uint State, Protect, Type;
    }

    private sealed record VirtualCommit(ulong Private, ulong Mapped, ulong Image);

    private static VirtualCommit ScanVirtualCommit()
    {
        ulong privateBytes = 0, mapped = 0, image = 0;
        nuint address = 0;
        var size = (nuint)Marshal.SizeOf<MemoryRegion>();
        while (VirtualQuery(address, out var info, size) == size)
        {
            var next = info.BaseAddress + info.RegionSize;
            if (next <= address) break;
            address = next;
            if (info.State != 0x1000) continue; // MEM_COMMIT
            switch (info.Type)
            {
                case 0x20000: privateBytes += info.RegionSize; break;
                case 0x40000: mapped += info.RegionSize; break;
                case 0x1000000: image += info.RegionSize; break;
            }
        }
        return new VirtualCommit(privateBytes, mapped, image);
    }
    [DllImport("kernel32.dll", ExactSpelling = true)] private static extern bool K32GetProcessMemoryInfo(nint process, ref MemoryCounters counters, uint size);

    [StructLayout(LayoutKind.Sequential)]
    private struct MemoryCounters
    {
        public uint Size, Faults;
        public nuint PeakWorkingSet, WorkingSet, PeakPagedPool, PagedPool, PeakNonPagedPool, NonPagedPool;
        public nuint PageFile, PeakPageFile, PrivateUsage, PrivateWorkingSet;
        public ulong SharedCommit;
    }

    internal static long? PrivateWorkingSet(nint process)
    {
        var size = (uint)Marshal.SizeOf<MemoryCounters>();
        var counters = new MemoryCounters { Size = size };
        return K32GetProcessMemoryInfo(process, ref counters, size) ? (long)counters.PrivateWorkingSet : null;
    }

    private static int RefreshRate()
    {
        var dc = GetDC(0);
        if (dc == 0) return 0;
        try { return GetDeviceCaps(dc, 116); }
        finally { ReleaseDC(0, dc); }
    }
}
