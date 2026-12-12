using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Input;
using System.Windows.Interop;
using static LightExplorer.App.ExplorerInterop;
using static LightExplorer.App.ShellNative;

namespace LightExplorer.App;

internal sealed class ExplorerBrowserHost(Func<string, bool> allows, bool frames, ExplorerNetworkTrace? trace = null,
    bool pcInputEnabled = false, bool fullNavigation = false) : HwndHost
{
    private static readonly SemaphoreSlim unsolicitedResolution = new(1);
    private IExplorerBrowser? browser;
    private nint handle;
    private nint computer;
    private nint currentPidl;
    private uint? cookie;
    private bool initialized;
    private Site? site;
    private Navigation? pending;
    private bool filling;
    private bool resizeDeferred;
    private string inputReason = "initial";
    public int ProbeDelayMilliseconds { get; set; }
    public bool ProbeSyncWait { get; set; }
    public bool IsPending => pending is not null;
    public long RequestId { get; private set; }
    private int? requestTab;
    private string requestOrigin = "app";
    private string requestKind = "unknown";
    public void SetActiveRequest(long request, int tab, string origin, string location)
    {
        RequestId = request;
        requestTab = tab;
        requestOrigin = origin;
        requestKind = ExplorerTrial.LocationKind(location);
    }
    private readonly TaskCompletionSource ready = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private int error;
    private sealed record Navigation(nint Target, TaskCompletionSource<bool> Done);

    public string? CurrentLocation { get; private set; }
    public string? CurrentShellName { get; private set; }
    public int PaneQueries => site?.NavigationQueries ?? 0;
    public int ViewCount { get; private set; }
    public string? FailureReason { get; private set; }
    public event Action<string?, long>? OpenRequested;
    public event Func<MSG, bool>? Shortcut;

    protected override HandleRef BuildWindowCore(HandleRef hwndParent)
    {
        const uint hostStyle = 0x56000000 | 0x08000000; // Existing child/clip styles plus WS_DISABLED.
        handle = CreateWindowExW(0, "STATIC", "", hostStyle, 0, 0, 1, 1, hwndParent.Handle, 0, 0, 0);
        if (handle == 0)
        {
            ready.TrySetException(new System.ComponentModel.Win32Exception(Marshal.GetLastPInvokeError()));
            return new HandleRef(this, 0);
        }
        try
        {
            var type = Type.GetTypeFromCLSID(new Guid("71F96385-DDD6-48D3-A0C1-AE06E8B055FB"), true)!;
            browser = (IExplorerBrowser)Activator.CreateInstance(type)!;
            site = new Site(this, frames);
            Check(((IObjectWithSite)browser).SetSite(site));
            // Public folder-view flags. A diagnostic navigation boundary is applied separately.
            var settings = new FolderSettings { ViewMode = 4, Flags = 0x100 }; // FVM_DETAILS | FWF_NODROP
            GetClientRect(handle, out var rect);
            Mark("Initialize", "begin");
            var hr = browser.Initialize(handle, in rect, in settings);
            Mark("Initialize", "end", hr);
            Check(hr);
            initialized = true;
            Check(browser.SetOptions((frames ? 2u : 0u) | 4u | 8u | 0x80u));
            Check(browser.Advise(site, out var subscription));
            cookie = subscription;
        }
        catch (Exception ex) when (ex is COMException or InvalidCastException)
        {
            error = ex.HResult;
            TearDownBrowser();
        }
        ready.TrySetResult();
        return new HandleRef(this, handle);
    }

    public async Task<bool> NavigateAsync(string location, Func<bool> isCurrent)
    {
        await ready.Task.WaitAsync(TimeSpan.FromSeconds(10));
        if (browser is null) throw new COMException("ExplorerBrowser initialization failed.", error);
        if (pending is not null) throw new InvalidOperationException("Only one navigation may be pending.");
        FailureReason = null;
        SetHostInput(false, "navigation-in-progress");
        var isComputer = location == ComputerLocation;
        if (computer == 0) computer = await Task.Run(() =>
        {
            Mark("SHGetKnownFolderIDList", "begin");
            var hr = SHGetKnownFolderIDList(in Computer, 0, 0, out var known);
            Mark("SHGetKnownFolderIDList", "end", hr);
            Check(hr);
            return known;
        });
        var (target, shellName) = isComputer ? (ILClone(computer), (string?)null) : await Task.Run(() =>
        {
            Mark("fixture-validation", "begin");
            var permitted = allows(location);
            Mark("fixture-validation", "end", permitted ? 1 : 0);
            Audit("scope", permitted ? "allowed" : "outside-or-unavailable", allowed: permitted);
            if (!permitted) return (0, (string?)null);
            var item = ParseLocation(location);
            return (item, ExplorerTrial.IsVirtual(location) ? ShellName(item, 0, request: null) : null);
        });
        if (target == 0)
        {
            FailureReason = "検証対象として確認できないか、アクセスできない場所です";
            return false;
        }
        if (isComputer) Audit("scope", "pc-allowed", allowed: true);
        if (!isCurrent())
        {
            Marshal.FreeCoTaskMem(target);
            return false;
        }
        var entry = new Navigation(target, new(TaskCreationOptions.RunContinuationsAsynchronously));
        pending = entry;
        // After entering BrowseToIDList, reuse requires a new confirmed physical location.
        CurrentLocation = null;
        CurrentShellName = null;
        try
        {
            if (isComputer && ProbeSyncWait)
            {
                Mark("synthetic-owner-thread-wait", "begin");
                Thread.Sleep(ProbeDelayMilliseconds);
                Mark("synthetic-owner-thread-wait", "end");
            }
            Mark("BrowseToIDList", "begin");
            var hr = browser.BrowseToIDList(target, 0); // SBSP_ABSOLUTE
            Mark("BrowseToIDList", "end", hr);
            Check(hr);
            if (!await entry.Done.Task) return false;
            if (isComputer && !ProbeSyncWait && ProbeDelayMilliseconds > 0)
            {
                Mark("synthetic-completion-wait", "begin");
                await Task.Delay(ProbeDelayMilliseconds);
                Mark("synthetic-completion-wait", "end");
            }
            Marshal.FreeCoTaskMem(currentPidl);
            currentPidl = target;
            target = 0;
            CurrentLocation = location;
            CurrentShellName = shellName;
            return true;
        }
        finally
        {
            pending = null;
            Marshal.FreeCoTaskMem(target);
            if (!isCurrent()) SetHostInput(false, "navigation-superseded");
            else if (CurrentLocation is null) SetHostInput(false, "navigation-failed");
            if (resizeDeferred && isCurrent()) ResizeBrowser();
        }
    }

    private void Mark(string operation, string phase, int? value = null) => trace?.Mark(RequestId, operation, phase, value);

    private void Audit(string phase, string reason, int? value = null, bool? allowed = null) =>
        trace?.Mark(RequestId, "shell-navigation", phase, value, navigation:
            new NavigationAudit(requestTab, requestOrigin, requestKind, reason, allowed));

    internal ExplorerInputSnapshot CaptureInput() => ExplorerInputDiagnostics.Capture(handle, this, inputReason);

    internal void TraceInput(string phase, long? request = null)
    {
        if (trace is not null) trace.Mark(request ?? RequestId, "hwnd-input", phase, input: CaptureInput());
    }

    internal void ApplyAcceptedInput()
    {
        if (pending is not null || CurrentLocation is null) return;
        if (CurrentLocation == ComputerLocation)
            SetHostInput(pcInputEnabled, pcInputEnabled ? "pc-input-enabled" : "pc-display-only");
        else
            SetHostInput(true, "local-folder");
    }

    internal void SuspendInput() => SetHostInput(false, "display-cancelled");

    private void SetHostInput(bool enabled, string reason)
    {
        if (handle == 0 || inputReason == reason && IsWindowEnabled(handle) == enabled) return;
        inputReason = reason;
        Mark("EnableWindow", reason + "-begin", enabled ? 1 : 0);
        EnableWindow(handle, enabled);
        Mark("EnableWindow", reason + "-end", enabled ? 1 : 0);
        TraceInput("policy-applied");
    }

    private nint ParseLocation(string location)
    {
        Mark("SHParseDisplayName", "begin");
        var hr = SHParseDisplayName(location, 0, out var item, 0, out _);
        Mark("SHParseDisplayName", "end", hr);
        Check(hr);
        return item;
    }

    public int Count(uint flags = 2) => WithView<IFolderView, int>(view =>
    {
        Mark("ItemCount", "begin");
        var hr = view.ItemCount(flags, out var count);
        Mark("ItemCount", "end", hr == 0 ? count : -1);
        return hr == 0 ? count : -1;
    }, -1);
    public uint Mode => WithView<IFolderView, uint>(view => view.GetCurrentViewMode(out var mode) == 0 ? mode : 0, 0);
    public void RefreshView() => WithView<IShellView, int>(view =>
    {
        Mark("IShellView.Refresh", "begin");
        var hr = view.Refresh();
        Mark("IShellView.Refresh", "end", hr);
        return hr;
    }, Abort);

    public async Task<int> ProbeResultsAsync(string[] paths)
    {
        await ready.Task.WaitAsync(TimeSpan.FromSeconds(10));
        if (browser is null) throw new COMException("ExplorerBrowser initialization failed.", error);
        if (CurrentLocation is not null) throw new InvalidOperationException("A dedicated results view is required.");
        SetHostInput(false, "search-results-probe");
        filling = true;
        try { Check(browser.FillFromObject(0, 0x200)); } // EBF_NODROPTARGET
        finally { filling = false; }
        return WithView<IFolderView, int>(view =>
        {
            var iid = typeof(IResultsFolder).GUID;
            Check(view.GetFolder(in iid, out var folder));
            try
            {
                var results = (IResultsFolder)folder;
                var added = 0;
                foreach (var path in paths)
                {
                    if (!allows(System.IO.Path.GetDirectoryName(path)!)) continue;
                    Check(SHParseDisplayName(path, 0, out var pidl, 0, out _));
                    try
                    {
                        Check(results.AddIDList(pidl, out var child));
                        Marshal.FreeCoTaskMem(child);
                        added++;
                    }
                    finally { Marshal.FreeCoTaskMem(pidl); }
                }
                return added;
            }
            finally { Release(folder); }
        }, -1);
    }

    public string[] ChildClasses()
    {
        var classes = new SortedSet<string>(StringComparer.Ordinal);
        var buffer = new System.Text.StringBuilder(256);
        EnumChildWindows(handle, (window, _) =>
        {
            if (GetClassNameW(window, buffer, buffer.Capacity) > 0) classes.Add(buffer.ToString());
            return true;
        }, 0);
        return [.. classes];
    }

    public string[] ReadSelection()
    {
        if (CurrentLocation is null || ExplorerTrial.IsVirtual(CurrentLocation) || IsPending) return [];
        var parent = currentPidl;
        Mark("ReadSelection", "begin");
        try
        {
            return WithView<IFolderView, string[]>(view =>
            {
                var iid = typeof(IEnumIdList).GUID;
                if (view.Items(1, in iid, out var items) < 0 || items is not IEnumIdList list)
                {
                    Release(items);
                    return [];
                }
                try
                {
                    var names = new List<string>();
                    while (names.Count < 64 && list.Next(1, out var child, out var fetched) == 0 && fetched == 1)
                    {
                        var absolute = ILCombine(parent, child);
                        try { if (LocationOf(absolute) is { } name) names.Add(name); }
                        finally { Marshal.FreeCoTaskMem(absolute); Marshal.FreeCoTaskMem(child); }
                    }
                    return [.. names];
                }
                finally { Release(items); }
            }, []);
        }
        finally { Mark("ReadSelection", "end"); }
    }

    public async Task RestoreSelectionAsync(string[] paths, Func<bool>? isCurrent = null)
    {
        if (CurrentLocation is null || ExplorerTrial.IsVirtual(CurrentLocation)) return;
        var location = CurrentLocation;
        var items = paths.Length == 0 ? [] : await Task.Run(() =>
        {
            var resolved = new List<nint>();
            foreach (var path in paths.Take(64))
            {
                if (!string.Equals(System.IO.Path.GetDirectoryName(path), location, StringComparison.OrdinalIgnoreCase)) continue;
                try { resolved.Add(ParseLocation(path)); }
                catch (COMException) { } // A selected file may no longer exist.
            }
            return resolved;
        });
        try
        {
            if (CurrentLocation != location || isCurrent?.Invoke() == false) return;
            WithView<IShellView, int>(view =>
            {
                if (items.Count == 0) return view.SelectItem(0, 0x4); // SVSI_DESELECTOTHERS
                var flags = 0x1u | 0x4u | 0x8u | 0x10u; // select, clear others, ensure visible, focus
                foreach (var item in items)
                    if (view.SelectItem(ILFindLastID(item), flags) >= 0) flags = 1;
                return 0;
            }, Abort);
        }
        finally { foreach (var item in items) Marshal.FreeCoTaskMem(item); }
    }

    private TValue WithView<TView, TValue>(Func<TView, TValue> action, TValue missing) where TView : class
    {
        if (browser is null) return missing;
        var iid = typeof(TView).GUID;
        Mark("GetCurrentView", "begin");
        var hr = browser.GetCurrentView(in iid, out var view);
        Mark("GetCurrentView", "end", hr);
        if (hr < 0) return missing;
        try { return view is TView typed ? action(typed) : missing; }
        finally { Release(view); }
    }

    protected override bool TabIntoCore(TraversalRequest request)
    {
        if (pending is not null || !IsVisible || !IsEnabled || handle == 0 || !IsWindowEnabled(handle) ||
            CurrentLocation is null || CurrentLocation == ComputerLocation && !pcInputEnabled)
            return false;
        return WithView<IShellView, bool>(view =>
        {
            if (view.GetWindow(out var window) < 0 || window == 0 || view.UIActivate(2) < 0) return false;
            if (!ShellViewHasFocus(window)) SetFocus(window);
            var focused = ShellViewHasFocus(window);
            Mark("shell-focus", "tab-into", focused ? 1 : 0);
            TraceInput("tab-into");
            return focused;
        }, false);
    }

    private static bool ShellViewHasFocus(nint window)
    {
        var focus = GetFocus();
        return focus == window || IsChild(window, focus);
    }

    protected override bool TranslateAcceleratorCore(ref MSG msg, ModifierKeys modifiers) =>
        Shortcut?.Invoke(msg) == true || base.TranslateAcceleratorCore(ref msg, modifiers);

    protected override void OnWindowPositionChanged(Rect rcBoundingBox)
    {
        base.OnWindowPositionChanged(rcBoundingBox);
        if (pending is not null) resizeDeferred = true;
        else ResizeBrowser();
    }

    private void ResizeBrowser()
    {
        if (handle == 0 || browser is null || !GetClientRect(handle, out var rect)) return;
        resizeDeferred = false;
        Mark("SetRect", "begin");
        Mark("SetRect", "end", browser.SetRect(0, rect));
    }

    protected override void DestroyWindowCore(HandleRef hwnd)
    {
        ready.TrySetCanceled();
        pending?.Done.TrySetCanceled();
        TearDownBrowser();
        if (hwnd.Handle != 0) DestroyWindow(hwnd.Handle);
        handle = 0;
    }

    private void TearDownBrowser()
    {
        if (browser is { } owned)
        {
            browser = null;
            if (cookie is { } id)
            {
                Mark("Unadvise", "begin");
                Mark("Unadvise", "end", owned.Unadvise(id));
            }
            if (initialized)
            {
                Mark("Destroy", "begin");
                Mark("Destroy", "end", owned.Destroy());
            }
            if (owned is IObjectWithSite withSite) withSite.SetSite(null);
            Release(owned);
        }
        cookie = null;
        initialized = false;
        Marshal.FreeCoTaskMem(computer);
        computer = 0;
        Marshal.FreeCoTaskMem(currentPidl);
        currentPidl = 0;
        site = null;
    }

    private string? LocationOf(nint pidl)
    {
        if (pidl == 0) return null;
        if (computer != 0 && ILIsEqual(pidl, computer)) return ComputerLocation;
        return FileSystemLocation(pidl);
    }

    private string? FileSystemLocation(nint pidl, long? source = null) =>
        ShellName(pidl, 0x80058000, source); // SIGDN_FILESYSPATH

    private string? ShellName(nint pidl, uint format, long? request)
    {
        var id = request ?? RequestId;
        trace?.Mark(id, "SHGetNameFromIDList", "begin");
        var hr = SHGetNameFromIDList(pidl, format, out var name);
        trace?.Mark(id, "SHGetNameFromIDList", "end", hr);
        try { return hr == 0 ? Marshal.PtrToStringUni(name) : null; }
        finally { Marshal.FreeCoTaskMem(name); }
    }

    private int OnPending(nint pidl)
    {
        if (filling) return 0;
        if (pending is { } request && pidl != 0 && ILIsEqual(pidl, request.Target))
        {
            Audit("pending", "matched-validated-request", 0, true);
            return 0;
        }
        var isPc = pidl != 0 && computer != 0 && ILIsEqual(pidl, computer);
        var src = RequestId;
        var tab = requestTab;
        if (!fullNavigation && CurrentLocation == ComputerLocation)
            Mark("navigation-policy", "unsolicited-from-pc-rejected");
        if (pending is null && CurrentLocation is not null && (fullNavigation || CurrentLocation != ComputerLocation) &&
            IsVisible && pidl != 0 && unsolicitedResolution.Wait(0))
        {
            // Take ownership before returning. Resolve the copied PIDL outside the callback.
            var owned = ILClone(pidl);
            if (owned == 0) unsolicitedResolution.Release();
            else
            {
                trace?.Mark(src, "shell-navigation", "pending", Abort, navigation:
                    new NavigationAudit(tab, "shell", isPc ? "pc" : "unresolved", "defer-for-validation"));
                _ = DispatchOpenAsync(owned, src, tab, isPc);
                return Abort;
            }
        }
        trace?.Mark(src, "shell-navigation", "pending", Abort, navigation:
            new NavigationAudit(tab, "shell", isPc ? "pc" : "unresolved",
                !fullNavigation && CurrentLocation == ComputerLocation ? "pc-origin-restricted" : "busy-hidden-or-invalid", false));
        return Abort;
    }

    internal async Task<int> ProbeUnsolicitedAsync(string fixtureFolder)
    {
        if (browser is null || pending is not null || pcInputEnabled)
            throw new InvalidOperationException("A fixture-only idle host is required.");
        var target = await Task.Run(() =>
        {
            if (!LightExplorer.Infrastructure.FixtureLocation.IsFixture(fixtureFolder))
                throw new InvalidOperationException("The probe can only open its generated fixture.");
            return ParseLocation(fixtureFolder);
        });
        try
        {
            // Enter the real callback as an unsolicited request, bypassing the app request queue.
            var hr = browser.BrowseToIDList(target, 0);
            Mark("probe-unsolicited", "browse-result", hr);
            return hr;
        }
        finally { Marshal.FreeCoTaskMem(target); }
    }

    private async Task DispatchOpenAsync(nint owned, long source, int? tab, bool isPc)
    {
        try
        {
            var location = isPc ? ComputerLocation : await Task.Run(() => FileSystemLocation(owned, source) ??
                (fullNavigation ? ShellName(owned, 0x80028000, source) : null)); // SIGDN_DESKTOPABSOLUTEPARSING
            var active = source == RequestId && pending is null && browser is not null && IsVisible;
            trace?.Mark(source, "shell-navigation", "resolved", navigation: new NavigationAudit(tab, "shell",
                ExplorerTrial.LocationKind(location), !active ? "stale-view" : location is null ? "unresolved" : "forward-to-window"));
            if (active) OpenRequested?.Invoke(location, source);
        }
        finally
        {
            Marshal.FreeCoTaskMem(owned);
            unsolicitedResolution.Release();
        }
    }

    private void OnFinished(nint pidl, bool success)
    {
        if (pending is { } request && pidl != 0 && ILIsEqual(pidl, request.Target))
        {
            Audit(success ? "completed" : "failed", "matched-request");
            request.Done.TrySetResult(success);
        }
        else
            Audit("notification-ignored", success ? "unmatched-completion" : "unmatched-failure");
    }

    [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    private sealed class Site(ExplorerBrowserHost host, bool frames) : IExplorerBrowserEvents, IShellServiceProvider, IPaneVisibility
    {
        private static readonly Guid NavigationPane = new("CB316B22-25F7-42B8-8A09-540D23A43C2F");
        public int NavigationQueries { get; private set; }
        public int OnNavigationPending(nint folder)
        {
            host.Mark("OnNavigationPending", "event");
            return host.OnPending(folder);
        }
        public int OnViewCreated(nint view)
        {
            host.Mark("OnViewCreated", "event");
            host.ViewCount++;
            host.TraceInput("view-created");
            return 0;
        }
        public int OnNavigationComplete(nint folder)
        {
            host.Mark("OnNavigationComplete", "event");
            host.TraceInput("navigation-complete");
            host.OnFinished(folder, true);
            return 0;
        }
        public int OnNavigationFailed(nint folder) { host.Mark("OnNavigationFailed", "event"); host.OnFinished(folder, false); return 0; }

        public int QueryService(in Guid service, in Guid iid, out nint instance)
        {
            if (service == typeof(IPaneVisibility).GUID && iid == service)
            {
                instance = Marshal.GetComInterfaceForObject<Site, IPaneVisibility>(this);
                return 0;
            }
            instance = 0;
            return unchecked((int)0x80004002); // E_NOINTERFACE
        }

        public int GetPaneState(in Guid pane, out uint state)
        {
            if (pane == NavigationPane) NavigationQueries++;
            state = (pane == NavigationPane && frames ? 1u : 2u) | 4u; // EPS_DEFAULT_ON/OFF | EPS_STATEMASK_FORCE
            return 0;
        }
    }
}
