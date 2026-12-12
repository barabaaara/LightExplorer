using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.App;

public partial class MainWindow : Window
{
    internal BrowserModel Model { get; }
    private readonly SettingsStore? settings;
    private string? settingsRevision;
    private readonly string? initialPath;
    private readonly string? treeMode;
    private readonly bool allowDiagnosticShell;
    private readonly ViewRequest request = new();
    private readonly DispatcherTimer watchTimer;
    private DirectoryMonitor? monitor;
    private readonly HashSet<string> favorites = new(StringComparer.Ordinal);
    private HashSet<string> remoteDrives = new(StringComparer.OrdinalIgnoreCase);
    private readonly ShellIcons icons = new();
    private readonly FileListSource fileListSource = new();
    private bool restoreSession = true;
    private bool switching;
    private bool closing;
    private bool savingOnClose;
    private DirectoryMonitor? applyingDelta;
    private bool displayedComplete;
    private bool syncingTree;
    private bool sorting;
    private long displayedEstimate;
    private readonly GridViewColumn parent = new()
    {
        Header = new GridViewColumnHeader { Content = "格納場所", Tag = "Parent" },
        Width = 190, DisplayMemberBinding = new System.Windows.Data.Binding("Parent")
    };
    private Task initialLoad = Task.CompletedTask;
    internal Task InitialLoad => initialLoad;
    internal bool BenchmarkStarted { get; set; }
    internal ScrollViewer? FileScroll => Descendant<ScrollViewer>(Files);
    internal ListView FileList => Files;
    internal ListBox TabStrip => Tabs;
    internal TreeView Tree => FolderTree;
    internal int MonitorCount => monitor is null ? 0 : 1;
    internal long RetainedTabBytes => cache.Bytes;
    internal long RetainedIconBytes => icons.RetainedBytes;
    internal (int Requests, int Hits, int Loads, double Milliseconds) IconMetrics =>
        (icons.Requests, icons.Hits, icons.Loads, icons.ShellMilliseconds);
    internal TabCacheMode CachePolicy
    {
        set => cache = NewCache(value);
    }
    internal bool Progressive { get; set; } = true;
    internal int HybridCount { get; set; } = 128;
    internal int HybridMilliseconds { get; set; } = 40;
    internal int RowResets { get; private set; }
    private int cacheTabs = 3;
    private int cacheMiB = 20;
    private int iconMiB = 8;
    private readonly CachePressurePolicy pressure = new();
    private DispatcherTimer? pressureTimer;
    private long pressureStart;
    internal int PressureChanges { get; private set; }
    internal long StartupClock { get; set; }
    internal Dictionary<string, double> StartupPhases { get; } = [];
    internal void StartupPhase(string name)
    {
        if (StartupClock != 0) StartupPhases.TryAdd(name, Stopwatch.GetElapsedTime(StartupClock).TotalMilliseconds);
    }
    internal void SetCacheBudget(int count, int mib)
    {
        cacheTabs = count;
        cacheMiB = mib;
        cache.SetLimits(count, mib * 1024L * 1024);
    }

    internal void SetIconBudget(int mib)
    {
        iconMiB = mib;
        icons.SetBudget(mib);
    }

    internal void EnablePressureTrial()
    {
        if (pressureTimer is not null) return;
        pressureStart = Stopwatch.GetTimestamp();
        pressureTimer = new DispatcherTimer(TimeSpan.FromSeconds(10), DispatcherPriority.ApplicationIdle, PressureTick, Dispatcher);
    }

    private void PressureTick(object? sender, EventArgs e)
    {
        using var process = Process.GetCurrentProcess();
        var memory = new ShellNative.SystemMemory { Length = (uint)System.Runtime.InteropServices.Marshal.SizeOf<ShellNative.SystemMemory>() };
        var systemHigh = ShellNative.GlobalMemoryStatusEx(ref memory) && memory.Load >= 90;
        switch (pressure.Observe(Stopwatch.GetElapsedTime(pressureStart), process.WorkingSet64, systemHigh))
        {
            case CachePressurePolicy.Change.Trim:
                cache.SetLimits(Math.Min(cacheTabs, 1), Math.Min(cacheMiB, 5) * 1024L * 1024);
                icons.SetBudget(Math.Min(iconMiB, 4));
                PressureChanges++;
                break;
            case CachePressurePolicy.Change.Restore:
                cache.SetLimits(cacheTabs, cacheMiB * 1024L * 1024);
                icons.SetBudget(iconMiB);
                PressureChanges++;
                break;
        }
    }
    internal bool UseIcons { get => icons.Enabled; set => icons.Enabled = value; }
    internal int SimulationDelay { get; set; }
    internal bool SimulationFailure { get; set; }
    internal bool DisableWatch { get; set; }
    internal Action<string>? LoadEvent { get; set; }
    internal bool LastSwitchCacheHit { get; private set; }
    private static readonly string Home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
    private WeightedLru<TabState, Snapshot> cache = NewCache(TabCacheMode.Weighted);
    private sealed record Snapshot(FileRow[] Rows, string Path, bool Hidden, string Sort, bool Descending);
    internal enum TabCacheMode { None, Count, Weighted }

    private static WeightedLru<TabState, Snapshot> NewCache(TabCacheMode mode) =>
        new(mode is TabCacheMode.None ? 0 : 3, mode is TabCacheMode.Weighted ? 20 * 1024 * 1024 : long.MaxValue);

    internal MainWindow(BrowserModel model, SettingsStore? settings, string? initialPath, string? treeMode,
        bool allowDiagnosticShell, ExplorerTrial? explorer = null)
    {
        Model = model;
        this.settings = settings;
        this.initialPath = initialPath;
        this.treeMode = treeMode;
        this.allowDiagnosticShell = allowDiagnosticShell;
        this.explorer = explorer;
        DataContext = model;
        InitializeComponent();
        if (explorer is not null) SetUpExplorerMode();
        Files.ItemsSource = fileListSource;
        watchTimer = new DispatcherTimer(TimeSpan.FromMilliseconds(200), DispatcherPriority.Background, WatchTick, Dispatcher);
        watchTimer.Stop();
    }

    private async void WindowLoaded(object sender, RoutedEventArgs e)
    {
        if (Model.Tabs.Count != 0) return;
        StartupPhase("window-loaded");
        StartupPhase("settings-start");
        var (saved, revision) = settings is null ? (null, null) : await Task.Run(settings.LoadWithRevision);
        settingsRevision = revision;
        StartupPhase("settings-end");
        if (closing || Model.Tabs.Count != 0) return;
        if (saved is not null)
        {
            restoreSession = saved.Restore;
            Width = ValidSize(saved.Width, MinWidth, 4000, Width);
            Height = ValidSize(saved.Height, MinHeight, 3000, Height);
            TreeColumn.Width = new GridLength(ValidSize(saved.TreeWidth, 130, 650, 222));
            var columns = ((GridView)Files.View).Columns;
            for (var i = 0; i < Math.Min(saved.Columns.Length, columns.Count); i++)
                columns[i].Width = ValidSize(saved.Columns[i], 25, 1500, columns[i].Width);
            Model.ShowHidden = saved.ShowHidden;
            foreach (var path in saved.Favorites.Take(100))
                if (TryLocation(path, out var favorite)) favorites.Add(favorite);
            if (restoreSession && initialPath is null)
            {
                foreach (var tab in saved.Tabs.Take(200))
                {
                    if (tab is null || !TryLocation(tab.Path, out var path)) continue;
                    Model.Tabs.Add(new TabState(path)
                    {
                        Group = tab.Group ?? "", Pinned = tab.Pinned, Color = ValidColor(tab.Color),
                        Sort = tab.Sort ?? "Name", Descending = tab.Descending
                    });
                }
            }
        }
        if (Model.Tabs.Count == 0) Model.Tabs.Add(new TabState(TryLocation(initialPath, out var start) ? start : DefaultLocation));
        StartupPhase("tabs-restored");
        ApplyTheme();
        initialLoad = StartAsync();
        await initialLoad;

        async Task StartAsync()
        {
            if (explorer is not null)
            {
                await SwitchAsync(Model.Tabs[Math.Clamp(saved?.Selected ?? 0, 0, Model.Tabs.Count - 1)]);
                return;
            }
            // Drive type and known-folder queries can block in Shell or on redirected paths.
            var drives = await Task.Run(ShellNative.GetDrives);
            StartupPhase("drive-types-ready");
            if (closing) return;
            remoteDrives = drives.Where(d => d.Remote).Select(d => d.Path).ToHashSet(StringComparer.OrdinalIgnoreCase);
            if (treeMode == "shell")
            {
                var host = new NativeTree();
                TreeHost.Children.Clear();
                TreeHost.Children.Add(host);
            }
            await SwitchAsync(Model.Tabs[Math.Clamp(saved?.Selected ?? 0, 0, Model.Tabs.Count - 1)]);
            if (!closing && treeMode != "shell")
                _ = Dispatcher.InvokeAsync(() => { _ = BuildTreeAsync(drives); }, DispatcherPriority.ContextIdle);
        }
    }

    private static double ValidSize(double value, double min, double max, double fallback) =>
        double.IsFinite(value) ? Math.Clamp(value, min, max) : fallback;

    private static string ValidColor(string? value) => value is { Length: 9 } && value[0] == '#' &&
        value.AsSpan(1).IndexOfAnyExcept("0123456789abcdefABCDEF") < 0 ? value : "#00000000";

    internal static bool TryPath(string? input, out string path)
    {
        path = "";
        try
        {
            var candidate = input?.Trim().Trim('"');
            if (string.IsNullOrEmpty(candidate) || candidate.StartsWith(@"\\.\", StringComparison.Ordinal) ||
                candidate.StartsWith(@"\\?\", StringComparison.Ordinal) || !Path.IsPathFullyQualified(candidate))
                return false;
            var full = Path.GetFullPath(candidate);
            // Alternate data streams and device paths do not belong in a folder navigation request.
            var root = Path.GetPathRoot(full)!;
            if (full.AsSpan(root.Length).Contains(':')) return false;
            path = Path.TrimEndingDirectorySeparator(full);
            return true;
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return false; }
    }

    private bool IsNetwork(string path) => path.StartsWith(@"\\", StringComparison.Ordinal) ||
        (explorer is { FullNavigation: true } trial && !trial.InFixture(path) && !ExplorerTrial.IsVirtual(path)) ||
        Path.GetPathRoot(path) is { } root && remoteDrives.Contains(root);

    internal async Task SwitchAsync(TabState tab)
    {
        if (closing || Model.Active == tab || !Model.Tabs.Contains(tab)) return;
        currentExplorer?.TraceInput("tab-switch-before", explorerEpoch + 1);
        if (explorer is not null) SaveExplorerSelection();
        var hit = cache.TryGet(tab, out var snapshot) && snapshot.Path == tab.Path && snapshot.Hidden == Model.ShowHidden &&
            snapshot.Sort == tab.Sort && snapshot.Descending == tab.Descending && tab.Query.Length == 0;
        cache.Remove(tab);
        if (Model.Active is { } old)
        {
            if (explorer is null || !shellDisplay || old.Query.Length != 0) RememberView(old);
            if (displayedComplete && old.Query.Length == 0)
                cache.Put(old, new Snapshot(Model.Rows, old.Path, Model.ShowHidden, old.Sort, old.Descending), displayedEstimate);
        }
        Model.Active = tab;
        switching = true;
        try { Tabs.SelectedItem = tab; }
        finally { switching = false; }
        LastSwitchCacheHit = hit;
        await LoadAsync(hit ? snapshot.Rows : null, origin: "tab");
    }

    internal TabState AddNewTab(string path)
    {
        var tab = new TabState(path);
        Model.Tabs.Add(tab);
        return tab;
    }

    internal async Task CloseAsync(TabState tab, bool confirm = true)
    {
        if (!Model.Tabs.Contains(tab) || tab.Pinned && confirm &&
            MessageBox.Show(this, "固定したタブを閉じますか？", "タブ", MessageBoxButton.YesNo,
                MessageBoxImage.Question, MessageBoxResult.No) != MessageBoxResult.Yes) return;
        var index = Model.Tabs.IndexOf(tab);
        var active = Model.Active == tab;
        cache.Remove(tab);
        if (active)
        {
            StopReading();
            Model.Active = null;
        }
        switching = true;
        try { Model.Tabs.Remove(tab); }
        finally { switching = false; }
        if (explorer is not null) RemoveExplorerTab(tab);
        if (active) await SwitchAsync(Model.Tabs.Count == 0 ? AddNewTab(DefaultLocation) :
            Model.Tabs[Math.Min(index, Model.Tabs.Count - 1)]);
    }

    private void StopReading()
    {
        request.Cancel();
        StopWatch();
        Model.Loading = false;
    }

    private void StopWatch()
    {
        watchTimer.Stop();
        monitor?.Dispose();
        monitor = null;
    }

    internal Task NavigateAsync(string destination) => NavigateFromAsync(destination, "app");

    private Task NavigateFromAsync(string? destination, string origin)
    {
        if (Model.Active is not { } tab) return Task.CompletedTask;
        if (!TryLocation(destination, out var path))
        {
            Model.Status = explorer is null ? "ドライブまたは共有の絶対パスを入力してください" :
                explorer.FullNavigation ? "移動できません · 指定した試験範囲外、または解決できない場所です" :
                "検証用フォルダー、または PC を指定してください";
            NetworkTrace?.Mark(explorerEpoch, "navigation", "denied", ExplorerInterop.Abort, navigation:
                new NavigationAudit(tab.DiagnosticId, origin, ExplorerTrial.LocationKind(destination), "outside-or-unresolved", false));
            return Task.CompletedTask;
        }
        if (tab.Path == path && tab.Query.Length == 0 && (explorer is null || Model.Loading))
            return explorer is null ? ReloadAsync() : Task.CompletedTask;
        if (explorer?.FullNavigation == true)
        {
            if (origin == "shell" && string.Equals(path, tab.Path, StringComparison.OrdinalIgnoreCase) && tab.Query.Length == 0)
                return Task.CompletedTask;
            return LoadAsync(move: new ExplorerMove(path, origin), origin: origin);
        }
        tab.Navigate(path);
        tab.Query = "";
        tab.Selection = [];
        tab.ScrollOffset = 0;
        return LoadAsync(origin: origin);
    }

    internal Task SearchAsync(string query)
    {
        if (Model.Active is not { } tab) return Task.CompletedTask;
        if (explorer is not null && ExplorerTrial.IsVirtual(tab.Path) && !string.IsNullOrWhiteSpace(query))
        {
            Model.Status = "検索するには検証用フォルダーを開いてください";
            return Task.CompletedTask;
        }
        tab.Query = query.Trim();
        tab.ScrollOffset = 0;
        tab.Selection = [];
        return LoadAsync();
    }

    internal Task ReloadAsync()
    {
        if (Model.Active is not { } tab) return Task.CompletedTask;
        if (explorer is not null && shellDisplay && tab.Query.Length == 0 && Model.Loading) return Task.CompletedTask;
        if (explorer is not null && shellDisplay && ShellViewVisible && !IsExplorerBusy && tab.Query.Length == 0 &&
            currentExplorer?.CurrentLocation == tab.Path)
        {
            currentExplorer.RefreshView();
            NetworkTrace?.Mark(explorerEpoch, "navigation", "refresh", navigation:
                new NavigationAudit(tab.DiagnosticId, "app", ExplorerTrial.LocationKind(tab.Path), "view-refresh"));
            currentExplorer.TraceInput("refresh-returned");
            return Task.CompletedTask;
        }
        RememberView(tab);
        return LoadAsync();
    }

    internal void CancelReading()
    {
        if (!Model.Loading) return;
        if (explorer is not null && shellDisplay)
        {
            NetworkTrace?.Mark(explorerEpoch, "cancel-display", "accepted");
            explorerEpoch++;
            request.Cancel();
            ExplorerSurface.Visibility = Visibility.Hidden;
            currentExplorer?.SuspendInput();
            currentExplorer?.TraceInput("display-cancelled");
            Model.Loading = false;
            Model.Status = "表示を中止しました · Windows Shell の処理終了を待っています";
            return;
        }
        StopReading();
        displayedComplete = false;
        Model.Status = $"{Model.Rows.Length:N0} 件 · 中止しました";
    }

    private async Task LoadAsync(FileRow[]? cached = null, ExplorerMove? move = null, string origin = "app")
    {
        if (Model.Active is not { } tab || closing || closeAfterExplorer) return;
        StopWatch();
        var (generation, token) = request.Begin();
        var query = move is null ? tab.Query : "";
        var path = move?.Destination ?? tab.Path;
        var recovery = false;
        if (explorer is not null)
        {
            var epoch = ++explorerEpoch;
            var explicitRecovery = requestLocalRecovery;
            requestLocalRecovery = false;
            NetworkTrace?.Mark(epoch, path == ExplorerInterop.ComputerLocation ? "request-pc" : "request-local", "begin");
            if (query.Length == 0)
            {
                if (move is null && !explicitRecovery && ShowRetainedExplorer(tab, epoch)) return;
                recovery = move is null && explorer.LocalRecovery && (explicitRecovery || IsExplorerBusy) &&
                    !ExplorerTrial.IsVirtual(path) && (!explorer.FullNavigation || explorer.InFixture(path));
                if (!recovery)
                {
                    await LoadExplorerAsync(tab, epoch, token, move, origin);
                    return;
                }
            }
            shellDisplay = false;
            displayedExplorerTab = null;
            ExplorerSurface.Visibility = Visibility.Hidden;
            Files.Visibility = Visibility.Collapsed;
            Model.Loading = false;
            Model.Status = "検証フォルダーを確認中…";
            bool allowed;
            try { allowed = await Model.Reader.RunIoAsync(IsNetwork(path), () => explorer.Allows(path), token); }
            catch (OperationCanceledException) when (token.IsCancellationRequested) { return; }
            if (!allowed)
            {
                if (request.IsCurrent(generation)) Model.Status = "検証範囲外、または利用できない場所です";
                return;
            }
            if (!request.IsCurrent(generation)) return;
        }
        var network = IsNetwork(path) || SimulationDelay > 0 || SimulationFailure;
        var columns = ((GridView)Files.View).Columns;
        if (query.Length != 0 && !columns.Contains(parent)) columns.Insert(2, parent);
        if (query.Length == 0) columns.Remove(parent);
        Model.Address = path;
        Model.Query = query;
        BuildBreadcrumb(path);
        Back.IsEnabled = tab.CanBack;
        Forward.IsEnabled = tab.CanForward;
        SyncTree(path);
        displayedComplete = false;
        Model.Loading = true;
        Model.Status = cached is null ? (query.Length == 0 ? "読み込み中…" : "検索中…") : "キャッシュを表示・再検証中…";
        ApplyRows(cached ?? [], restore: cached is not null);
        if (explorer is not null) Files.Visibility = Visibility.Visible;
        if (cached is not null) LoadEvent?.Invoke("cache");
        var published = false;
        var lastPublish = Stopwatch.GetTimestamp();
        List<FileRow>? results = null;
        FileRow[] terminal = [];
        DirectoryMonitor? newMonitor = null;
        DirectoryRead? read = null;
        var watchFailed = false;
        try
        {
            if (cached is not null)
            {
                // Give the newly selected snapshot a render opportunity before revalidation.
                await Dispatcher.Yield(DispatcherPriority.ContextIdle);
                token.ThrowIfCancellationRequested();
            }
            if (query.Length == 0 && !DisableWatch && SimulationDelay == 0 && !SimulationFailure)
            {
                try
                {
                    newMonitor = await Model.Reader.RunIoAsync(network, () => new DirectoryMonitor(path), token);
                    if (!request.IsCurrent(generation)) return;
                    monitor = newMonitor;
                    newMonitor = null;
                }
                catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { watchFailed = true; }
            }
            token.ThrowIfCancellationRequested();
            StartupPhase("enumeration-requested");
            read = Model.Reader.Start(new ReadOptions(path, query, Model.ShowHidden, Progressive, network,
                SimulationDelay, SimulationFailure, query.Length == 0 ? HybridCount : 0, HybridMilliseconds), token);
            await foreach (var batch in read.Batches.ReadAllAsync(token))
            {
                if (!request.IsCurrent(generation)) return;
                if (!batch.Provisional && results is null)
                {
                    terminal = batch.Rows;
                    continue;
                }
                results ??= [];
                results.AddRange(batch.Rows);
                if (batch.Provisional && cached is null && (!published || Stopwatch.GetElapsedTime(lastPublish).TotalMilliseconds >= 85))
                {
                    if (published && (Files.SelectedItems.Count > 0 || FileScroll?.VerticalOffset > 0)) RememberView(tab);
                    ApplyRows([.. results], restore: published);
                    Model.Status = $"{results.Count:N0} 件 · {(query.Length == 0 ? "読み込み中" : "検索中")}（暫定順）";
                    if (!published)
                    {
                        StartupPhase("first-list-committed");
                        LoadEvent?.Invoke("first");
                        // Allow the initial visible batch to be rendered even if the producer is ahead.
                        await Dispatcher.Yield(DispatcherPriority.Background);
                    }
                    published = true;
                    lastPublish = Stopwatch.GetTimestamp();
                }
            }
            var result = await read.Completion;
            if (!request.IsCurrent(generation)) return;
            var order = new FileRowOrder(tab.Sort, tab.Descending);
            var (sorted, estimate, sameAsCache) = await Task.Run(() =>
            {
                var array = results?.ToArray() ?? terminal;
                Array.Sort(array, order);
                var size = array.Sum(static row => row.EstimatedBytes) + 8L * array.Length;
                return (array, size, cached is not null && array.SequenceEqual(cached));
            }, token);
            if (!request.IsCurrent(generation)) return;
            if (cached is not null || published && (tab.Selection.Length == 0 && tab.ScrollOffset == 0 ||
                Files.SelectedItems.Count > 0 || FileScroll?.VerticalOffset > 0)) RememberView(tab);
            if (!sameAsCache) ApplyRows(sorted, restore: true);
            displayedEstimate = estimate;
            if (!published && cached is null) LoadEvent?.Invoke("first");
            StartupPhase("first-list-committed");
            StartupPhase("final-list-committed");
            displayedComplete = result.Error is null && !result.Capped && result.Unreadable == 0;
            Model.Status = $"{sorted.Length:N0} 件" + (result.Error is null ? "" : $" · {result.Error}") +
                (result.Unreadable > 0 ? $" · 読めなかったフォルダー {result.Unreadable:N0}" : "") +
                (result.SkippedLinks > 0 ? $" · リンクを除外 {result.SkippedLinks:N0}" : "") +
                (result.Capped ? " · 検索上限に達しました。条件を絞ってください" : "") +
                (watchFailed ? " · 変更監視不可（F5で再取得）" : "");
            if (recovery)
            {
                Model.Status += " · ローカルの応急表示";
                NetworkTrace?.Mark(explorerEpoch, "local-recovery", "rows-applied", sorted.Length);
            }
            if (result.Error is null && monitor is not null) watchTimer.Start();
            else StopWatch();
            LoadEvent?.Invoke("complete");
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { }
        finally
        {
            newMonitor?.Dispose();
            if (read is not null && !read.Completion.IsCompleted)
                _ = read.Completion.ContinueWith(static t => _ = t.Exception, TaskContinuationOptions.OnlyOnFaulted);
            if (request.IsCurrent(generation)) Model.Loading = false;
        }
    }

    private void RememberView(TabState tab)
    {
        tab.ScrollOffset = FileScroll?.VerticalOffset ?? 0;
        tab.Selection = Files.SelectedItems.OfType<FileRow>().Take(512).Select(row => row.FullPath).ToArray();
    }

    private void ApplyRows(FileRow[] rows, bool restore)
    {
        var tab = Model.Active;
        if (!ReferenceEquals(Model.Rows, rows) && (Model.Rows.Length != 0 || rows.Length != 0))
        {
            Model.Rows = rows;
            fileListSource.Replace(rows);
            RowResets++;
        }
        if (!restore || tab is null)
        {
            FileScroll?.ScrollToTop();
            return;
        }

        if (tab.Selection.Length > 0)
        {
            var selection = tab.Selection.ToHashSet(StringComparer.Ordinal);
            Files.SelectedItems.Clear();
            foreach (var row in rows)
                if (selection.Contains(row.FullPath)) Files.SelectedItems.Add(row);
        }
        var offset = tab.ScrollOffset;
        if (offset == 0 && FileScroll?.VerticalOffset == 0) return;
        var current = request.Generation;
        _ = Dispatcher.InvokeAsync(() =>
        {
            if (request.IsCurrent(current) && ReferenceEquals(Model.Rows, rows)) FileScroll?.ScrollToVerticalOffset(offset);
        }, DispatcherPriority.Loaded);
    }

    internal void SimulateWatchOverflow() => monitor?.Changes.Overflow();

    private async void WatchTick(object? sender, EventArgs e)
    {
        if (Model.Loading || Model.Active is not { Query.Length: 0 } tab || monitor is not { } activeMonitor ||
            applyingDelta == activeMonitor)
            return;
        var change = activeMonitor.Changes.Take();
        if (change.Reload)
        {
            await ReloadAsync();
            return;
        }
        if (change.Paths.Length == 0) return;
        applyingDelta = activeMonitor;
        try
        {
            var source = Model.Rows;
            var hidden = Model.ShowHidden;
            var order = new FileRowOrder(tab.Sort, tab.Descending);
            var (updated, estimate) = await Model.Reader.RunIoAsync(IsNetwork(tab.Path), () =>
            {
                var byPath = source.ToDictionary(row => row.FullPath, StringComparer.Ordinal);
                foreach (var path in change.Paths)
                {
                    var latest = DirectoryReader.ReadOne(path, hidden);
                    if (latest is null) byPath.Remove(path);
                    else byPath[path] = latest;
                }
                var rows = byPath.Values.ToArray();
                Array.Sort(rows, order);
                return (rows, rows.Sum(static row => row.EstimatedBytes) + 8L * rows.Length);
            }, CancellationToken.None);
            if (monitor != activeMonitor || Model.Active != tab) return;
            if (!ReferenceEquals(Model.Rows, source))
            {
                activeMonitor.Changes.Overflow();
                return;
            }
            RememberView(tab);
            ApplyRows(updated, restore: true);
            displayedEstimate = estimate;
            Model.Status = $"{updated.Length:N0} 件 · 変更を反映";
            var node = FindNode(Model.Roots, tab.Path);
            if (node is { Expanded: true } &&
                !node.Children.Select(child => child.Path).ToHashSet(StringComparer.Ordinal)
                    .SetEquals(updated.Where(row => row.IsFolder).Select(row => row.FullPath)))
                FillChildren(node, updated);
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex))
        {
            if (monitor == activeMonitor) activeMonitor.Changes.Overflow();
        }
        finally { if (applyingDelta == activeMonitor) applyingDelta = null; }
    }

    internal async Task SortAsync(string column)
    {
        if (sorting || Model.Loading || Model.Active is not { } tab) return;
        sorting = true;
        var source = Model.Rows;
        var generation = request.Generation;
        tab.Descending = tab.Sort == column && !tab.Descending;
        tab.Sort = column;
        var orderDescending = tab.Descending;
        var order = new FileRowOrder(tab.Sort, orderDescending);
        try
        {
            var rows = await Task.Run(() =>
            {
                var sorted = source.ToArray();
                Array.Sort(sorted, order);
                return sorted;
            });
            if (!request.IsCurrent(generation) || !ReferenceEquals(Model.Rows, source)) return;
            RememberView(tab);
            ApplyRows(rows, restore: true);
        }
        finally { sorting = false; }
    }
    private async void WindowClosing(object? sender, CancelEventArgs e)
    {
        if (closing)
        {
            e.Cancel = savingOnClose;
            return;
        }
        if (fileOperationRunning)
        {
            e.Cancel = true;
            Model.Status = "ファイル操作の終了を待っています";
            return;
        }
        if (explorer is not null && IsExplorerBusy)
        {
            e.Cancel = true;
            closeAfterExplorer = true;
            request.Cancel();
            NetworkTrace?.Mark(explorerEpoch, "window-close", "deferred");
            Model.Status = "Windows Shell の処理が戻ってから終了します";
            return;
        }
        closing = true;
        if (pressureTimer is not null)
        {
            pressureTimer.Stop();
            pressureTimer.Tick -= PressureTick;
        }
        request.Dispose();
        StopWatch();
        treeExpand?.Cancel();
        icons.Dispose();
        shellWorker?.Dispose();
        CloseExplorers();
        if (settings is null) return;
        var columns = ((GridView)Files.View).Columns.Where(c => c != parent).Select(c => c.ActualWidth).ToArray();
        var state = new SavedSession(1, Model.Active is null ? 0 : Model.Tabs.IndexOf(Model.Active),
            Model.Tabs.Select(t => new SavedTab(t.Path, t.Pinned, t.Group, t.Color, t.Sort, t.Descending)).ToArray(),
            Model.ShowHidden, ActualWidth, ActualHeight, TreeColumn.ActualWidth, columns, [.. favorites], restoreSession);
        e.Cancel = true;
        savingOnClose = true;
        IsEnabled = false;
        await Dispatcher.Yield(DispatcherPriority.Background);
        try
        {
            var saved = await Task.Run(() =>
            {
                using var mutex = new Mutex(false, @"Local\LightExplorer.Settings");
                bool locked;
                try { locked = mutex.WaitOne(0); }
                catch (AbandonedMutexException) { locked = true; }
                if (!locked) return false;
                try { return settings.SaveIfUnchanged(state, settingsRevision); }
                finally { mutex.ReleaseMutex(); }
            });
            if (!saved)
                MessageBox.Show(this, "設定の変更または読み込みエラーを検出したため、既存の設定を保持しました。",
                    Title, MessageBoxButton.OK, MessageBoxImage.Information);
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex) || ex is System.Security.SecurityException)
        {
            MessageBox.Show(this, "設定を保存できませんでした。", Title, MessageBoxButton.OK, MessageBoxImage.Warning);
        }
        finally
        {
            savingOnClose = false;
            Close();
        }
    }

    private static T? Ancestor<T>(DependencyObject? element) where T : DependencyObject
    {
        while (element is not null)
        {
            if (element is T match) return match;
            element = element is Visual or System.Windows.Media.Media3D.Visual3D
                ? VisualTreeHelper.GetParent(element) : LogicalTreeHelper.GetParent(element);
        }
        return null;
    }

    internal static T? Descendant<T>(DependencyObject parent) where T : DependencyObject
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            var child = VisualTreeHelper.GetChild(parent, i);
            if (child is T match) return match;
            if (Descendant<T>(child) is { } found) return found;
        }
        return null;
    }

    private nint Handle => new WindowInteropHelper(this).Handle;
}
