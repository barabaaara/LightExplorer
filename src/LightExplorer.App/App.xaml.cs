using System.Diagnostics;
using System.IO;
using System.Windows;
using LightExplorer.Infrastructure;

namespace LightExplorer.App;

public partial class App : Application
{
    private readonly long started = Stopwatch.GetTimestamp();
    private ExplorerNetworkTrace? networkTrace;

    protected override void OnExit(ExitEventArgs e)
    {
        networkTrace?.Dispose();
        base.OnExit(e);
    }

    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        var args = e.Args;
        if (args.Contains("--software-rendering"))
            System.Windows.Media.RenderOptions.ProcessRenderMode = System.Windows.Interop.RenderMode.SoftwareOnly;
        string? After(string flag) => Array.IndexOf(args, flag) is var i && i >= 0 && i + 1 < args.Length ? args[i + 1] : null;
        string[] ValuesAfter(string flag) => args.Select((arg, index) => arg == flag
            ? index + 1 < args.Length ? args[index + 1] : "" : null).OfType<string>().ToArray();
        var benchmark = After("--benchmark");
        var output = After("--output");
        var pcInputRequested = args.Contains("--explorer-pc-input-enabled");
        var fullNavigationRequested = args.Contains("--explorer-full-navigation");
        var fixtureNavigationProbe = args.Contains("--explorer-navigation-probe");
        var secondaryFixture = After("--explorer-probe-root");
        var allowedRoots = ValuesAfter("--explorer-allow-root");
        var allowedShellItems = ValuesAfter("--explorer-allow-shell");
        ExplorerNavigationScope? navigationScope = null;
        if (fullNavigationRequested
                ? !ExplorerNavigationScope.TryCreate(allowedRoots, allowedShellItems, out navigationScope)
                : allowedRoots.Length != 0 || allowedShellItems.Length != 0)
        {
            Shutdown(2);
            return;
        }
        ExplorerTrial? explorer = null;
        if (args.Contains("--explorer-browser"))
        {
            var fixture = After("--explorer-browser");
            var views = After("--explorer-views") ?? "1";
            if (fixture is null || !ExplorerTrial.TryCreate(fixture, views, !args.Contains("--explorer-list-only"), out explorer))
            {
                Shutdown(2);
                return;
            }
            explorer = explorer! with { LocalRecovery = args.Contains("--explorer-local-recovery") };
            if (args.Contains("--explorer-network-log"))
            {
                try
                {
                    var diagnostic = After("--explorer-network-log");
                    if (diagnostic is null || !Path.IsPathFullyQualified(diagnostic)) { Shutdown(2); return; }
                    networkTrace = new ExplorerNetworkTrace(diagnostic, Dispatcher);
                }
                catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex) || ex is System.Security.SecurityException)
                { Shutdown(2); return; }
            }
        }
        if (benchmark is not null && (output is null || !Path.IsPathFullyQualified(benchmark) || !FixtureLocation.IsFixture(benchmark)))
        {
            Shutdown(2);
            return;
        }
        if (fixtureNavigationProbe)
        {
            // Exercise the full routing and history only against generated fixtures.
            // This probe does not enable input on PC or accept any external approvals.
            if (fullNavigationRequested || pcInputRequested || explorer is null ||
                !string.Equals(benchmark, explorer.Root, StringComparison.OrdinalIgnoreCase))
            {
                Shutdown(2);
                return;
            }
            var approvedForProbe = explorer.Root;
            if (secondaryFixture is not null)
            {
                if (!ExplorerTrial.TryCreate(secondaryFixture, "1", true, out var secondTrial) ||
                    string.Equals(explorer.Root, secondTrial!.Root, StringComparison.OrdinalIgnoreCase))
                {
                    Shutdown(2);
                    return;
                }
                secondaryFixture = secondTrial.Root;
                approvedForProbe = Path.Combine(secondaryFixture, "files-101");
            }
            if (!ExplorerNavigationScope.TryCreate([approvedForProbe], [], out var fixtureScope))
            {
                Shutdown(2);
                return;
            }
            explorer = explorer with { NavigationScope = fixtureScope };
        }
        if (pcInputRequested || fullNavigationRequested)
        {
            if (explorer is null) { Shutdown(2); return; }
            var mode = fullNavigationRequested ? "実用動作検証" : "PC 入力許可";
            var introduction = fullNavigationRequested
                ? $"PC の入力を許可します。指定した試験対象に移動できるようになります。\n試験ルート {navigationScope!.RootCount} 件、Shell 項目 {navigationScope.ShellItemCount} 件。\n\n"
                : "PC の一覧とナビゲーションペインへの入力を有効にします。\n\n";
            var answer = MessageBox.Show(introduction +
                "業務ファイル、実際の共有、ホストの共有フォルダーを持ち込まない隔離 VM 専用です。" +
                "クラウドサービスには試験アカウントとダミーデータを使用してください。" +
                "Windows Shell の標準コマンドによるファイル変更を完全には防止できません。\n\n" +
                "隔離環境での検証を開始しますか？",
                $"Light Explorer · {mode}（隔離試験用）", MessageBoxButton.YesNo,
                MessageBoxImage.Warning, MessageBoxResult.No);
            if (answer != MessageBoxResult.Yes) { Shutdown(0); return; }
            explorer = explorer with { PcInputEnabled = true, NavigationScope = navigationScope };
            networkTrace?.Mark(0, "pc-input-mode", "confirmed");
            if (navigationScope is not null) networkTrace?.Mark(0, "full-navigation", "confirmed");
        }
        var tree = After("--tree");
        var startupPath = benchmark is not null ? Path.Combine(benchmark, "files-100") : After("--path");
        var settings = benchmark is null && !args.Contains("--no-session")
            ? new SettingsStore(explorer is null
                ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "LightExplorer", "settings.json")
                : Path.Combine(explorer.Root, explorer.FullNavigation
                    ? "explorer-full-navigation-session.json" : "explorer-poc-session.json")) : null;
        var window = new MainWindow(new BrowserModel(new DirectoryReader()), settings, startupPath, tree,
            allowDiagnosticShell: args.Contains("--native-menu"), explorer);
        window.NetworkTrace = networkTrace;
        if (benchmark is not null)
        {
            window.StartupClock = started;
            window.StartupPhase("window-constructor-returned");
            if (Array.Find(args, arg => arg.StartsWith("--load-mode=", StringComparison.Ordinal)) is { } mode)
            {
                window.Progressive = mode != "--load-mode=all";
                if (mode == "--load-mode=progressive") window.HybridCount = 0;
            }
        }
        window.UseIcons = !args.Contains("--no-icons");
        if (args.Contains("--cache-pressure")) window.EnablePressureTrial();
        MainWindow = window;
        if (benchmark is not null)
            window.ContentRendered += async (_, _) =>
            {
                if (window.BenchmarkStarted) return;
                window.BenchmarkStarted = true;
                window.StartupPhase("first-content-rendered");
                try
                {
                    if (fixtureNavigationProbe)
                        await ExplorerNetworkProbe.RunNavigationAsync(window, benchmark, output!, secondaryFixture);
                    else if (args.Contains("--explorer-input-probe") && explorer is not null)
                        await ExplorerNetworkProbe.RunInputAsync(window, benchmark, output!);
                    else if (args.Contains("--explorer-network-probe"))
                        await ExplorerNetworkProbe.RunAsync(window, benchmark, output!, args.Contains("--probe-sync-wait"));
                    else if (args.Contains("--explorer-comparison"))
                        await ExplorerBenchmark.RunAsync(window, benchmark, output!, started, args);
                    else
                        await Benchmark.RunAsync(window, benchmark, output!, started, args);
                    Shutdown(0);
                }
                catch (Exception ex)
                {
                    File.WriteAllText(output! + ".error", ex.GetType().Name + "\n" + ex.StackTrace);
                    Shutdown(1);
                }
            };

        window.StartupPhase("before-show");
        window.Show();
        window.StartupPhase("show-returned");
    }
}
