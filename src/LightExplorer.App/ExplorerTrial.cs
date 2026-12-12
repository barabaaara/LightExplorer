using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using LightExplorer.Core;
using LightExplorer.Infrastructure;
using static LightExplorer.App.ExplorerInterop;

namespace LightExplorer.App;

internal sealed record ExplorerTrial(string Root, int Limit, bool KeepPerTab, bool Frames)
{
    public string Start => Path.Combine(Root, "files-100");
    public bool LocalRecovery { get; init; }
    public bool PcInputEnabled { get; init; }
    public ExplorerNavigationScope? NavigationScope { get; init; }
    public bool FullNavigation => NavigationScope is not null;

    public static bool TryCreate(string path, string views, bool frames, out ExplorerTrial? trial)
    {
        trial = null;
        if (!MainWindow.TryPath(path, out var root) ||
            !string.Equals(Path.GetDirectoryName(root), FixtureLocation.BasePath, StringComparison.OrdinalIgnoreCase) ||
            !FixtureLocation.IsFixture(root))
            return false;
        var limit = views switch { "1" => 1, "2" => 2, "3" => 3, "all" => 30, _ => 0 };
        if (limit == 0 || !FixtureLocation.IsFixture(Path.Combine(root, "files-100"))) return false;
        trial = new ExplorerTrial(root, limit, views == "all", frames);
        return true;
    }

    public bool InScope(string path) => path == ComputerLocation || InFixture(path) ||
        NavigationScope?.Includes(path) == true;

    public bool InFixture(string path) => MainWindow.TryPath(path, out var full) &&
        (full.Equals(Root, StringComparison.OrdinalIgnoreCase) ||
            full.StartsWith(Root + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase));

    public bool Allows(string path) => path == ComputerLocation ||
        (InFixture(path) && FixtureLocation.IsFixture(path) && Directory.Exists(path)) ||
        NavigationScope?.Allows(path) == true;

    public static bool IsVirtual(string path) => path == ComputerLocation || ExplorerNavigationScope.IsNamespaceName(path);

    public static string LocationKind(string? path) => path switch
    {
        null => "unknown",
        ComputerLocation => "pc",
        _ when IsVirtual(path) => "shell",
        _ when path.StartsWith(@"\\", StringComparison.Ordinal) => "unc",
        _ when Path.IsPathFullyQualified(path) => "drive-path",
        _ => "unknown"
    };
}

public partial class MainWindow
{
    private readonly ExplorerTrial? explorer;
    private readonly SemaphoreSlim explorerNavigation = new(1);
    private readonly LinkedList<ExplorerEntry> explorerViews = [];
    private ExplorerBrowserHost? currentExplorer;
    private TabState? displayedExplorerTab;
    private long explorerEpoch;
    private ExplorerEntry? busyExplorer;
    private bool shellDisplay;
    private bool closeAfterExplorer;
    private bool requestLocalRecovery;
    private sealed record ExplorerEntry(TabState? Tab, ExplorerBrowserHost Host);
    private sealed record ExplorerMove(string Destination, string Origin, int HistoryDirection = 0);

    internal ExplorerNetworkTrace? NetworkTrace { get; set; }
    internal int ExplorerProbeDelay { get; set; }
    internal bool ExplorerProbeSyncWait { get; set; }
    internal bool IsExplorerBusy => explorerNavigation.CurrentCount == 0;
    internal bool RecoveryListVisible => !shellDisplay && Files.IsVisible;
    internal bool ShellViewVisible => currentExplorer?.IsVisible == true;
    private string DefaultLocation => explorer?.Start ?? Home;
    internal ExplorerTrial? ShellTrial => explorer;
    internal ExplorerBrowserHost? ActiveExplorer => currentExplorer;
    internal int ExplorerHosts => explorerViews.Count;

    internal async Task<(int Added, int Count)> ProbeNativeResultsAsync(string[] paths)
    {
        var host = new ExplorerBrowserHost(explorer!.Allows, false, NetworkTrace);
        ExplorerSurface.Visibility = Visibility.Visible;
        ExplorerSurface.Children.Add(host);
        try
        {
            var added = await host.ProbeResultsAsync(paths);
            await Task.Delay(120);
            return (added, host.Count());
        }
        finally
        {
            ExplorerSurface.Children.Remove(host);
            host.Dispose();
            ExplorerSurface.Visibility = Visibility.Collapsed;
        }
    }

    private bool TryLocation(string? input, out string path)
    {
        if (explorer is not null && (input == "PC" ||
            string.Equals(input, ComputerLocation, StringComparison.OrdinalIgnoreCase)))
        {
            path = ComputerLocation;
            return true;
        }
        if (explorer?.FullNavigation == true)
        {
            if (ExplorerNavigationScope.TryNamespaceName(input, out var shellName))
            {
                path = string.Equals(shellName, "::" + Computer.ToString("B"), StringComparison.OrdinalIgnoreCase)
                    ? ComputerLocation : shellName;
                return explorer.InScope(path);
            }
            return ExplorerNavigationScope.TryFilePath(input, out path) && explorer.InScope(path);
        }
        return TryPath(input, out path) && (explorer is null || explorer.InScope(path));
    }

    private void SetUpExplorerMode()
    {
        var pcInputEnabled = explorer!.PcInputEnabled;
        Title += explorer.FullNavigation ? " · 実用動作検証（隔離試験用）" :
            pcInputEnabled ? " · PC 入力許可（隔離試験用）" : " · ExplorerBrowser 検証用";
        TreeHost.Visibility = Visibility.Collapsed;
        Grid.SetColumn(Files, 0);
        Grid.SetColumnSpan(Files, 3);
        var pc = new Button
        {
            Content = "PC", Margin = new Thickness(0, 0, 4, 0),
            ToolTip = pcInputEnabled ? "PC を表示します。隔離環境で一覧とペインの操作を検証できます。"
                : "PC を表示します。この検証版では PC の一覧とペインの入力を無効にしています。"
        };
        pc.Click += async (_, _) => await NavigateAsync(ComputerLocation);
        var fixture = new Button { Content = "検証用", Margin = new Thickness(0, 0, 4, 0) };
        fixture.Click += async (_, _) => await NavigateAsync(DefaultLocation);
        if (Back.Parent is StackPanel navigation)
        {
            navigation.Children.Add(pc);
            navigation.Children.Add(fixture);
            if (explorer!.LocalRecovery)
            {
                var local = new Button { Content = "ローカル応急表示", Margin = new Thickness(0, 0, 4, 0) };
                local.Click += async (_, _) =>
                {
                    if (Model.Active is not { } tab) return;
                    requestLocalRecovery = true;
                    if (explorer.FullNavigation && !explorer.InFixture(tab.Path))
                        await SwitchAsync(AddNewTab(DefaultLocation));
                    else if (tab.Path == ComputerLocation) await NavigateAsync(DefaultLocation);
                    else await LoadAsync();
                };
                navigation.Children.Add(local);
            }
        }
    }

    private string PcViewStatus => explorer!.PcInputEnabled
        ? "PC 入力許可（隔離試験用） · 標準 Shell による変更操作が可能な場合があります"
        : "PC は表示専用です · 一覧とペインの入力は無効 · 検証用ボタンで戻れます";

    private void PrepareExplorerDisplay(TabState tab)
    {
        shellDisplay = true;
        displayedComplete = false;
        Files.Visibility = Visibility.Collapsed;
        if (Model.Rows.Length != 0) ApplyRows([], restore: false);
        Model.SelectionInfo = "";
        Model.Address = tab.Path;
        Model.Query = "";
        BuildBreadcrumb(tab.Path);
        Back.IsEnabled = tab.CanBack;
        Forward.IsEnabled = tab.CanForward;
    }

    private bool ShowRetainedExplorer(TabState tab, long epoch)
    {
        if (explorer!.Limit < 2 || !IsExplorerBusy ||
            explorerViews.FirstOrDefault(entry => entry != busyExplorer && entry.Tab == tab &&
                entry.Host.CurrentLocation == tab.Path) is not { } retained) return false;
        PrepareExplorerDisplay(tab);
        if (currentExplorer is not null) currentExplorer.Visibility = Visibility.Hidden;
        explorerViews.Remove(retained);
        explorerViews.AddFirst(retained);
        ExplorerSurface.Visibility = Visibility.Visible;
        currentExplorer = retained.Host;
        currentExplorer.Visibility = Visibility.Visible;
        currentExplorer.SetActiveRequest(epoch, tab.DiagnosticId, "tab", tab.Path);
        currentExplorer.ApplyAcceptedInput();
        displayedExplorerTab = tab;
        Model.Loading = false;
        Model.Status = (tab.Path == ComputerLocation ? PcViewStatus : "保持済みの Shell ビュー") +
            " · 別の要求は応答待ち";
        NetworkTrace?.Mark(epoch, "retained-view", "visible");
        currentExplorer.TraceInput("retained-view-visible");
        return true;
    }

    private async Task LoadExplorerAsync(TabState tab, long epoch, CancellationToken token, ExplorerMove? move, string origin)
    {
        var location = move?.Destination ?? tab.Path;
        var audit = new NavigationAudit(tab.DiagnosticId, move?.Origin ?? origin,
            ExplorerTrial.LocationKind(location), "requested");
        PrepareExplorerDisplay(tab);
        Model.Loading = true;
        Model.Status = "Shell ビューを読み込み中…";
        NetworkTrace?.Mark(epoch, "navigation", "loading");
        NetworkTrace?.Mark(epoch, "navigation", "request", navigation: audit);
        if (currentExplorer is not null) currentExplorer.Visibility = Visibility.Hidden;
        _ = ReportWaitingAsync();
        var acquired = false;
        ExplorerEntry? entry = null;
        try
        {
            await explorerNavigation.WaitAsync(token);
            acquired = true;
            if (!IsCurrent()) return;
            if (location == ComputerLocation)
            {
                // Give the status chrome a render opportunity before entering the Shell STA call.
                await System.Windows.Threading.Dispatcher.Yield(System.Windows.Threading.DispatcherPriority.Background);
                if (!IsCurrent()) return;
            }
            entry = busyExplorer = GetExplorer(tab);
            var host = entry.Host;
            host.SetActiveRequest(epoch, tab.DiagnosticId, audit.Origin, location);
            host.ProbeDelayMilliseconds = ExplorerProbeDelay;
            host.ProbeSyncWait = ExplorerProbeSyncWait;
            ExplorerSurface.Visibility = Visibility.Visible;
            host.Visibility = Visibility.Visible;
            currentExplorer = host;
            var needsNavigation = !string.Equals(host.CurrentLocation, location, StringComparison.OrdinalIgnoreCase);
            var success = !needsNavigation || await host.NavigateAsync(location, IsCurrent);
            if (!IsCurrent()) return;
            if (!success)
            {
                DropExplorer(entry);
                Model.Status = host.FailureReason ?? "Shell が移動に失敗しました · F5 で元の場所を再表示できます";
                NetworkTrace?.Mark(epoch, "navigation", "failed", navigation: audit with { Reason = "view-not-committed" });
                return;
            }
            var historyUpdated = false;
            if (move is not null)
            {
                if (move.HistoryDirection != 0) historyUpdated = tab.Travel(move.HistoryDirection);
                else if (!string.Equals(tab.Path, location, StringComparison.OrdinalIgnoreCase))
                {
                    tab.Navigate(location);
                    historyUpdated = true;
                }
                tab.Query = "";
            }
            tab.ShellDisplayName = host.CurrentShellName;
            if (move is not null || tab.ShellDisplayName is not null) PrepareExplorerDisplay(tab);
            host.ApplyAcceptedInput();
            if (needsNavigation || explorer!.Limit == 1 && displayedExplorerTab != tab)
                await host.RestoreSelectionAsync(tab.Selection, IsCurrent);
            if (!IsCurrent()) return;
            displayedExplorerTab = tab;
            Model.Status = tab.Path == ComputerLocation
                ? PcViewStatus
                : explorer!.FullNavigation ? "Shell ビュー · 承認した試験範囲で検証中" :
                    "Shell ビュー · 生成済みデータで検証中";
            NetworkTrace?.Mark(epoch, "navigation", "accepted");
            NetworkTrace?.Mark(epoch, "navigation", "location-committed", navigation:
                audit with { Reason = "current-location-accepted", Allowed = true, HistoryUpdated = historyUpdated });
            host.TraceInput("navigation-accepted");
        }
        catch (Exception ex) when (ex is COMException or InvalidCastException or
            System.ComponentModel.Win32Exception or TimeoutException or OperationCanceledException)
        {
            if (entry is not null) DropExplorer(entry);
            if (IsCurrent())
                Model.Status = $"Shell ビューの移動に失敗しました (0x{ex.HResult:X8})";
            NetworkTrace?.Mark(epoch, "navigation", "failed", ex.HResult, navigation:
                audit with { Reason = "shell-call-failed" });
        }
        finally
        {
            if (IsCurrent()) Model.Loading = false;
            else NetworkTrace?.Mark(epoch, "navigation", "superseded");
            if (acquired)
            {
                busyExplorer = null;
                if (entry?.Tab is { } owner && !Model.Tabs.Contains(owner) && explorerViews.Contains(entry))
                    DropExplorer(entry);
                explorerNavigation.Release();
                if (closeAfterExplorer) _ = Dispatcher.BeginInvoke(Close);
            }
        }

        bool IsCurrent() => !closing && !closeAfterExplorer && !token.IsCancellationRequested &&
            epoch == explorerEpoch && tab == Model.Active;

        async Task ReportWaitingAsync()
        {
            try { await Task.Delay(1000, token); }
            catch (OperationCanceledException) { return; }
            if (IsCurrent() && Model.Loading)
            {
                Model.Status = "Windows Shell の応答を待っています · 表示は中止できます";
                NetworkTrace?.Mark(epoch, "navigation", "waiting");
            }
        }
    }

    private ExplorerEntry GetExplorer(TabState tab)
    {
        var useShared = explorer!.Limit == 1;
        var entry = explorerViews.FirstOrDefault(item => useShared || item.Tab == tab);
        if (entry is not null) explorerViews.Remove(entry);
        else
        {
            if (explorerViews.Count >= explorer.Limit) DropExplorer(explorerViews.Last!.Value);
            var host = new ExplorerBrowserHost(explorer.Allows, explorer.Frames, NetworkTrace,
                explorer.PcInputEnabled, explorer.FullNavigation);
            entry = new ExplorerEntry(useShared ? null : tab, host);
            host.OpenRequested += (path, sourceRequest) =>
            {
                var owner = Model.Active;
                var epoch = explorerEpoch;
                _ = Dispatcher.BeginInvoke(async () =>
                {
                    if (!closing && owner == Model.Active && epoch == explorerEpoch && sourceRequest == epoch &&
                        currentExplorer == host && host.IsVisible && owner?.Query.Length == 0)
                        await NavigateFromAsync(path, "shell");
                });
            };
            host.Shortcut += message => ExplorerShortcut(message.message, (int)message.wParam);
            ExplorerSurface.Children.Add(host);
        }
        explorerViews.AddFirst(entry);
        return entry;
    }

    private bool ExplorerShortcut(int message, int key)
    {
        if (message is not (0x100 or 0x104)) return false;
        var control = Keyboard.Modifiers.HasFlag(ModifierKeys.Control);
        var alt = Keyboard.Modifiers.HasFlag(ModifierKeys.Alt);
        Func<Task>? action = key switch
        {
            0x74 => ReloadAsync, // F5
            0x4C when control => () => { EditAddress(); return Task.CompletedTask; },
            0x57 when control && Model.Active is { } closingTab => () => CloseAsync(closingTab),
            0x54 when control => () => SwitchAsync(AddNewTab(Model.Active?.Path ?? DefaultLocation)),
            0x25 or 0x27 when alt => () => TravelAsync(key == 0x25 ? -1 : 1),
            0x09 when control && Model.Active is { } active => () => SwitchAsync(Model.Tabs[
                (Model.Tabs.IndexOf(active) + Model.Tabs.Count + (Keyboard.Modifiers.HasFlag(ModifierKeys.Shift) ? -1 : 1)) %
                Model.Tabs.Count]),
            _ => null
        };
        if (action is null) return false;
        _ = Dispatcher.BeginInvoke(async () => { if (!closing) await action(); });
        return true;
    }

    private void SaveExplorerSelection()
    {
        if (displayedExplorerTab is { } tab && tab == Model.Active && tab.Query.Length == 0 &&
            shellDisplay && currentExplorer is { IsPending: false } host && busyExplorer?.Host != host &&
            host.CurrentLocation == tab.Path)
        {
            try { tab.Selection = host.ReadSelection(); }
            catch (COMException) { tab.Selection = []; }
        }
    }

    private void RemoveExplorerTab(TabState tab)
    {
        NetworkTrace?.Mark(explorerEpoch, "tab-close", "accepted");
        if (explorerViews.FirstOrDefault(entry => entry.Tab == tab) is { } entry && entry != busyExplorer)
            DropExplorer(entry);
        if (displayedExplorerTab == tab) displayedExplorerTab = null;
    }

    private void DropExplorer(ExplorerEntry entry)
    {
        explorerViews.Remove(entry);
        ExplorerSurface.Children.Remove(entry.Host);
        entry.Host.Dispose();
        if (currentExplorer == entry.Host) currentExplorer = null;
    }

    private void CloseExplorers()
    {
        if (explorer is null) return;
        explorerEpoch++;
        while (explorerViews.First is { } entry) DropExplorer(entry.Value);
    }
}
