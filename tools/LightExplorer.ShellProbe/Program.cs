using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text.Json;
using LightExplorer.App;
using LightExplorer.Infrastructure;
using Kind = LightExplorer.App.ShellFileOperation.Kind;

internal static class Program
{
    private sealed record Sample(int Index, string Phase, int Gdi, int User, int Handles,
        int Threads, long WorkingSet, long PrivateBytes, int VisibleWindows);
    private sealed record Operation(int Index, string Kind, string Outcome, int HResult, bool DiskMatches);

    [STAThread]
    private static int Main(string[] args)
    {
        if (args is ["--safety", var fixture, var reportPath] && FixtureLocation.IsFixture(fixture))
            return VerifySafety(fixture, reportPath);
        if (args is ["--progress-copy", var progressFixture, var progressReport, var progressMode] &&
            FixtureLocation.IsFixture(progressFixture) && progressMode is "default" or "production")
            return VerifyProgressCopy(progressFixture, progressReport, progressMode);

        if (args.Length != 6 || !FixtureLocation.IsFixture(args[0]) ||
            !int.TryParse(args[4], out var count) || count is < 1 or > 110 ||
            !int.TryParse(args[5], out var delay) || delay is < 40 or > 5000 ||
            args[2] is not ("copy" or "move" or "rename" or "mixed") ||
            args[3] is not ("default" or "silent" or "no-sink" or "owner" or "fresh-sta" or
                "hide-locations" or "explicit-progress" or "production"))
        {
            Console.Error.WriteLine("Usage: <generated-fixture> <new-report.json> <copy|move|rename|mixed> <mode> <count> <settle-ms>");
            return 2;
        }

        var scratch = Directory.CreateDirectory(Path.Combine(args[0], "shell-probe-" + Guid.NewGuid().ToString("N"))).FullName;
        var scenario = args[2];
        var mode = args[3];
        var samples = new List<Sample>();
        var operations = new List<Operation>();
        var guard = false;
        using var report = File.Open(args[1], FileMode.CreateNew, FileAccess.Write, FileShare.Read);
        using var process = Process.GetCurrentProcess();
        var clock = Stopwatch.StartNew();
        ShellNative.Check(OleInitialize(0));
        nint owner = 0;
        try
        {
            if (mode == "owner")
            {
                owner = CreateWindowExW(0, "STATIC", "Light Explorer Shell probe", 0x80000000, 0, 0, 1, 1, 0, 0, 0, 0);
                if (owner == 0) throw new InvalidOperationException("Unable to initialize diagnostic window.");
            }
            Add(0, "initial");
            var initial = samples[^1];
            for (var index = 1; index <= count; index++)
            {
                var kind = scenario switch
                {
                    "rename" => Kind.Rename,
                    "move" => Kind.Move,
                    "mixed" when index % 2 == 0 => Kind.Move,
                    _ => Kind.Copy
                };
                var sourceDir = Directory.CreateDirectory(Path.Combine(scratch, $"source-{index:D3}")).FullName;
                var dest = Directory.CreateDirectory(Path.Combine(scratch, $"target-{index:D3}")).FullName;
                var source = Path.Combine(sourceDir, "元.bin");
                var folder = Directory.CreateDirectory(Path.Combine(sourceDir, "folder")).FullName;
                var child = Path.Combine(folder, "child.bin");
                var payload = SHA256.HashData(BitConverter.GetBytes(index));
                File.WriteAllBytes(source, payload);
                File.WriteAllBytes(child, payload);
                var expected = SHA256.HashData(payload);
                uint? flags = mode switch { "silent" => 4u, "hide-locations" => 0x80000000u, "production" => null, _ => 0u };
                var sources = kind == Kind.Rename ? new[] { source } : [source, folder];
                Add(index, "before");
                var peakGdi = samples[^1].Gdi;
                var peakUser = samples[^1].User;
                var peakWindows = 0;
                ShellFileOperation.Result? result = null;
                using var completed = new ManualResetEventSlim();
                var sampler = new Thread(() =>
                {
                    while (!completed.IsSet)
                    {
                        peakGdi = Math.Max(peakGdi, GetGuiResources(process.Handle, 0));
                        peakUser = Math.Max(peakUser, GetGuiResources(process.Handle, 1));
                        peakWindows = Math.Max(peakWindows, VisibleWindows());
                        completed.Wait(10);
                    }
                }) { IsBackground = true };
                sampler.Start();
                try
                {
                    ShellFileOperation.Result Execute() => ShellFileOperation.Execute(kind, sources, dest, "renamed.bin",
                        owner, flags, mode == "no-sink", mode == "explicit-progress");
                    if (mode == "fresh-sta")
                    {
                        var ready = new TaskCompletionSource<ShellFileOperation.Result>();
                        var worker = new Thread(() =>
                        {
                            try
                            {
                                ShellNative.Check(OleInitialize(0));
                                try { ready.SetResult(Execute()); }
                                finally { OleUninitialize(); }
                            }
                            catch (Exception ex) { ready.TrySetException(ex); }
                        });
                        worker.SetApartmentState(ApartmentState.STA);
                        worker.Start();
                        worker.Join();
                        result = ready.Task.GetAwaiter().GetResult();
                    }
                    else result = Execute();
                }
                finally
                {
                    completed.Set();
                    sampler.Join();
                }
                Add(index, "immediate");
                samples.Add(samples[^1] with { Phase = "sampled-peak", Gdi = Math.Max(peakGdi, samples[^1].Gdi),
                    User = Math.Max(peakUser, samples[^1].User), VisibleWindows = Math.Max(peakWindows, samples[^1].VisibleWindows) });
                Pump(delay);
                Add(index, "settled");
                var target = kind == Kind.Rename ? Path.Combine(sourceDir, "renamed.bin") : Path.Combine(dest, "元.bin");
                var matches = HashMatches(target) && (kind == Kind.Copy ? HashMatches(source) : !File.Exists(source));
                if (kind != Kind.Rename)
                    matches &= HashMatches(Path.Combine(dest, "folder", "child.bin")) &&
                        (kind == Kind.Copy ? HashMatches(child) : !Directory.Exists(folder)) &&
                        Directory.GetFileSystemEntries(dest).Length == 2;
                operations.Add(new(index, kind.ToString(), result.Status.ToString(), result.FinishCode, matches));
                var peak = samples[^2];
                guard = peak.Gdi - initial.Gdi >= 100 || samples[^1].Gdi - initial.Gdi >= 100 ||
                    peak.WorkingSet >= 600L * 1024 * 1024 || samples[^1].WorkingSet >= 600L * 1024 * 1024;
                if (guard || !matches || mode != "no-sink" && !result.Succeeded) break;

                bool HashMatches(string path) => File.Exists(path) && SHA256.HashData(File.ReadAllBytes(path)).SequenceEqual(expected);
            }
            Pump(3000);
            Add(operations.Count, "idle-3s");
            Pump(7000);
            Add(operations.Count, "idle-10s");
        }
        finally
        {
            if (owner != 0) DestroyWindow(owner);
            OleUninitialize();
            Add(operations.Count, "ole-closed");
            JsonSerializer.Serialize(report, new { scenario, mode, requested = count, settleMs = delay, guard,
                elapsedSeconds = clock.Elapsed.TotalSeconds, operations, samples }, new JsonSerializerOptions { WriteIndented = true });
        }
        return operations.Count == count && operations.All(o => o.DiskMatches &&
            (mode == "no-sink" || o.Outcome == nameof(ShellFileOperation.Outcome.Completed))) && !guard ? 0 : 1;

        void Add(int index, string phase)
        {
            process.Refresh();
            samples.Add(new(index, phase, GetGuiResources(process.Handle, 0), GetGuiResources(process.Handle, 1),
                process.HandleCount, process.Threads.Count, process.WorkingSet64, process.PrivateMemorySize64, VisibleWindows()));
        }
    }

    private static int VerifySafety(string fixture, string reportPath)
    {
        using var report = File.Open(reportPath, FileMode.CreateNew, FileAccess.Write, FileShare.Read);
        const uint diagnosticErrorPolicy = 0x80100400; // hide locations, no error UI, stop on failure
        var root = Directory.CreateDirectory(Path.Combine(fixture, "shell-safety-" + Guid.NewGuid().ToString("N"))).FullName;
        var source = Directory.CreateDirectory(Path.Combine(root, "source")).FullName;
        var target = Directory.CreateDirectory(Path.Combine(root, "target")).FullName;
        var first = Path.Combine(source, "01-first.txt");
        var second = Path.Combine(source, "02-stop.txt");
        var locked = Path.Combine(source, "03-locked.txt");
        File.WriteAllText(first, "first fixture");
        File.WriteAllText(second, "fixture to leave intact");
        File.WriteAllText(locked, "fixture with exclusive read lock");
        var initial = new[] { first, second, locked }.ToDictionary(path => path,
            path => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))));
        ShellFileOperation.Result cancelled;
        ShellFileOperation.Result denied;
        ShellNative.Check(OleInitialize(0));
        try
        {
            cancelled = ShellFileOperation.Execute(Kind.Copy, [first, second], target, null, 0,
                diagnosticErrorPolicy, cancelBeforeCopyNumber: 2);
            using var handle = File.Open(locked, FileMode.Open, FileAccess.Read, FileShare.None);
            denied = ShellFileOperation.Execute(Kind.Copy, [locked], target, null, 0, diagnosticErrorPolicy);
        }
        finally { OleUninitialize(); }

        var firstTarget = Path.Combine(target, Path.GetFileName(first));
        var secondTarget = Path.Combine(target, Path.GetFileName(second));
        var lockedTarget = Path.Combine(target, Path.GetFileName(locked));
        var preserved = initial.All(entry => HasHash(entry.Key, entry.Value));
        var firstCompleted = HasHash(firstTarget, initial[first]);
        var secondUnwritten = !File.Exists(secondTarget);
        var lockedUnwritten = !File.Exists(lockedTarget);
        var cancellation = !cancelled.Succeeded && preserved && firstCompleted && secondUnwritten &&
            cancelled.ConfirmedRoots == 1 && cancelled.Status == ShellFileOperation.Outcome.Cancelled;
        var sharingError = !denied.Succeeded && preserved && lockedUnwritten && denied.ConfirmedRoots == 0;
        JsonSerializer.Serialize(report, new
        {
            preserved, firstCompleted, secondUnwritten, lockedUnwritten,
            cancellation = new { Passed = cancellation, cancelled.Status, cancelled.Aborted, cancelled.FinishCode,
                cancelled.Expected, cancelled.ConfirmedRoots, Items = cancelled.Items.Select(i => new { i.Code, i.State }) },
            sharingError = new { Passed = sharingError, denied.Status, denied.Aborted, denied.FinishCode,
                denied.Expected, denied.ConfirmedRoots, Items = denied.Items.Select(i => new { i.Code, i.State }) }
        }, new JsonSerializerOptions { WriteIndented = true, Converters = { new System.Text.Json.Serialization.JsonStringEnumConverter() } });
        return cancellation && sharingError ? 0 : 1;

        static bool HasHash(string path, string hash) => File.Exists(path) &&
            Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))) == hash;
    }

    private static int VerifyProgressCopy(string fixture, string reportPath, string mode)
    {
        var folder = Path.Combine(fixture, "files-10000");
        if (!FixtureLocation.IsFixture(folder)) throw new InvalidOperationException("Invalid copy fixture.");
        var files = Directory.GetFileSystemEntries(folder);
        if (files.Length != 10_000 || files.Any(path =>
            (File.GetAttributes(path) & (FileAttributes.ReparsePoint | FileAttributes.Directory)) != 0))
            throw new InvalidOperationException("Expected a flat generated fixture of 10,000 ordinary files.");

        using var report = File.Open(reportPath, FileMode.CreateNew, FileAccess.Write, FileShare.Read);
        var target = Directory.CreateDirectory(Path.Combine(fixture, "progress-" + Guid.NewGuid().ToString("N"))).FullName;
        using var process = Process.GetCurrentProcess();
        using var completed = new ManualResetEventSlim();
        var visibleBefore = VisibleWindows();
        var visibleDuring = visibleBefore;
        var firstVisibleMs = (double?)null;
        var peak = 0;
        var stopwatch = Stopwatch.StartNew();
        var sampler = new Thread(() =>
        {
            while (!completed.IsSet)
            {
                var visible = VisibleWindows();
                visibleDuring = Math.Max(visibleDuring, visible);
                if (visible > visibleBefore) firstVisibleMs ??= stopwatch.Elapsed.TotalMilliseconds;
                peak = Math.Max(peak, GetGuiResources(process.Handle, 0));
                completed.Wait(10);
            }
        }) { IsBackground = true };
        ShellFileOperation.Result result;
        ShellNative.Check(OleInitialize(0));
        sampler.Start();
        try
        {
            result = ShellFileOperation.Execute(Kind.Copy, [folder], target, null, 0,
                mode == "default" ? 0u : null);
        }
        finally
        {
            stopwatch.Stop();
            completed.Set();
            sampler.Join();
            Pump(1000);
            OleUninitialize();
        }
        var copied = Path.Combine(target, Path.GetFileName(folder));
        var matching = Directory.Exists(copied) && Directory.GetFiles(copied).Length == files.Length &&
            files.All(source =>
            {
                var output = Path.Combine(copied, Path.GetFileName(source));
                return File.Exists(source) && File.Exists(output) &&
                    SHA256.HashData(File.ReadAllBytes(source)).SequenceEqual(SHA256.HashData(File.ReadAllBytes(output)));
            });
        JsonSerializer.Serialize(report, new { mode, files = files.Length, elapsedMs = stopwatch.Elapsed.TotalMilliseconds,
            visibleBefore, visibleDuring, firstVisibleMs, peakGdi = peak, DiskMatches = matching,
            Result = result.Status.ToString(), result.FinishCode },
            new JsonSerializerOptions { WriteIndented = true });
        return result.Succeeded && matching ? 0 : 1;
    }

    private static void Pump(int milliseconds)
    {
        var end = Stopwatch.StartNew();
        while (end.ElapsedMilliseconds < milliseconds)
        {
            while (PeekMessageW(out var message, 0, 0, 0, 1))
            {
                TranslateMessage(in message);
                DispatchMessageW(in message);
            }
            Thread.Sleep(10);
        }
    }

    private static int VisibleWindows()
    {
        var count = 0;
        EnumWindows((window, _) =>
        {
            GetWindowThreadProcessId(window, out var pid);
            if (pid == Environment.ProcessId && IsWindowVisible(window)) count++;
            return true;
        }, 0);
        return count;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct Message
    {
        public nint Window;
        public uint Id;
        public nuint WParam;
        public nint LParam;
        public uint Time;
        public int X, Y;
        public uint Private;
    }
    private delegate bool EnumCallback(nint window, nint context);
    [DllImport("ole32.dll")] private static extern int OleInitialize(nint reserved);
    [DllImport("ole32.dll")] private static extern void OleUninitialize();
    [DllImport("user32.dll")] private static extern int GetGuiResources(nint process, uint flags);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumCallback callback, nint context);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window, out uint pid);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern nint CreateWindowExW(uint extendedStyle, string windowClass, string title, uint style,
        int x, int y, int width, int height, nint parent, nint menu, nint instance, nint parameter);
    [DllImport("user32.dll")] private static extern bool DestroyWindow(nint window);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool PeekMessageW(out Message message, nint window, uint lower, uint upper, uint flags);
    [DllImport("user32.dll")] private static extern bool TranslateMessage(in Message message);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern nint DispatchMessageW(in Message message);
}
