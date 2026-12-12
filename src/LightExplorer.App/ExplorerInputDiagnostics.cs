using System.Text;
using System.Windows;
using static LightExplorer.App.ExplorerInterop;

namespace LightExplorer.App;

internal sealed record ExplorerWindowInput(string ClassName, bool Enabled, bool DisabledStyle, bool Visible, bool Focused);

internal sealed record ExplorerInputTarget(string Role, ExplorerWindowInput Window, ExplorerWindowInput[] Ancestors)
{
    public bool EnabledThroughAncestors => Window.Enabled && !Window.DisabledStyle &&
        Ancestors.All(window => window.Enabled && !window.DisabledStyle);
}

internal sealed record ExplorerInputSnapshot(string Reason, bool WpfHostEnabled, bool WpfHitTestVisible,
    bool WpfVisible, bool WpfFocusWithin, bool? WpfWindowEnabled, bool Pending, ExplorerInputTarget[] Targets);

internal static class ExplorerInputDiagnostics
{
    public static ExplorerInputSnapshot Capture(nint host, ExplorerBrowserHost element, string reason)
    {
        const int maxChildren = 128;
        const int maxParents = 16;
        const uint parent = 1;  // GA_PARENT
        const int style = -16;  // GWL_STYLE
        const int disabled = 0x08000000;  // WS_DISABLED

        var focus = GetFocus();
        var buffer = new StringBuilder(256);
        var targets = new List<ExplorerInputTarget>();
        if (host != 0)
        {
            AddTarget("host", host);
            var visited = 0;
            EnumChildWindows(host, (child, _) =>
            {
                var childClass = ClassName(child);
                switch (childClass)
                {
                    case "SHELLDLL_DefView": AddTarget("list-container", child); break;
                    case "SysListView32" or "DirectUIHWND":
                        if (Parents(child).Any(ancestor => ClassName(ancestor) == "SHELLDLL_DefView"))
                            AddTarget("list-surface", child);
                        break;
                    case "NamespaceTreeControl": AddTarget("pane-container", child); break;
                    case "SysTreeView32": AddTarget("pane-tree", child); break;
                }
                return ++visited < maxChildren;
            }, 0);
        }
        return new(reason, element.IsEnabled, element.IsHitTestVisible, element.IsVisible,
            element.IsKeyboardFocusWithin, Window.GetWindow(element)?.IsEnabled, element.IsPending, [.. targets]);

        string ClassName(nint window) => GetClassNameW(window, buffer, buffer.Capacity) > 0 ? buffer.ToString() : "";

        IEnumerable<nint> Parents(nint window)
        {
            for (var i = 0; i < maxParents && (window = GetAncestor(window, parent)) != 0; i++)
                yield return window;
        }

        ExplorerWindowInput State(nint window) => new(ClassName(window), IsWindowEnabled(window),
            (GetWindowLongW(window, style) & disabled) != 0, IsWindowVisible(window), window == focus);

        void AddTarget(string role, nint window) =>
            targets.Add(new ExplorerInputTarget(role, State(window), Parents(window).Select(State).ToArray()));
    }
}
