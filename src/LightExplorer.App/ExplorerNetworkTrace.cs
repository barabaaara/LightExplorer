using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Threading.Channels;
using System.Windows.Threading;

namespace LightExplorer.App;

internal sealed record NavigationAudit(int? Tab, string Origin, string TargetKind, string Reason,
    bool? Allowed = null, bool? HistoryUpdated = null);

internal sealed class ExplorerNetworkTrace : IDisposable
{
    private readonly long start = Stopwatch.GetTimestamp();
    private readonly Channel<Sample> samples = Channel.CreateBounded<Sample>(new BoundedChannelOptions(2048)
    {
        SingleReader = true,
        FullMode = BoundedChannelFullMode.Wait
    });
    private readonly Task writer;
    private readonly Timer watchdog;
    private readonly DispatcherTimer heartbeat;
    private long lastTick = Stopwatch.GetTimestamp();
    private int dropped;
    private sealed record Sample(double Ms, int Thread, long Request, string Step, string Phase, int? Value,
        [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] ExplorerInputSnapshot? Input,
        [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] NavigationAudit? Navigation);

    public ExplorerNetworkTrace(string file, Dispatcher dispatcher)
    {
        var stream = new StreamWriter(new FileStream(file, FileMode.CreateNew, FileAccess.Write, FileShare.Read));
        writer = Task.Run(async () =>
        {
            using (stream)
            {
                stream.AutoFlush = true;
                await foreach (var sample in samples.Reader.ReadAllAsync())
                    await stream.WriteLineAsync(JsonSerializer.Serialize(sample));
                await stream.WriteLineAsync(JsonSerializer.Serialize(new { Dropped = Volatile.Read(ref dropped) }));
            }
        });
        heartbeat = new DispatcherTimer(TimeSpan.FromMilliseconds(50), DispatcherPriority.Input,
            (_, _) =>
            {
                var previous = Interlocked.Exchange(ref lastTick, Stopwatch.GetTimestamp());
                var gap = (int)Stopwatch.GetElapsedTime(previous).TotalMilliseconds;
                if (gap >= 100) Mark(0, "dispatcher", "gap", gap);
            }, dispatcher);
        watchdog = new Timer(_ => Mark(0, "dispatcher", "watchdog", (int)Stopwatch.GetElapsedTime(
            Interlocked.Read(ref lastTick)).TotalMilliseconds), null, 1000, 1000);
    }

    public void Mark(long request, string step, string phase, int? value = null, ExplorerInputSnapshot? input = null,
        NavigationAudit? navigation = null)
    {
        if (writer.IsCompleted) return;
        if (!samples.Writer.TryWrite(new Sample(Stopwatch.GetElapsedTime(start).TotalMilliseconds,
            Environment.CurrentManagedThreadId, request, step, phase, value, input, navigation))) Interlocked.Increment(ref dropped);
    }

    public void Dispose()
    {
        heartbeat.Stop();
        watchdog.Dispose();
        samples.Writer.TryComplete();
        try { writer.Wait(TimeSpan.FromSeconds(1)); }
        catch (AggregateException) { } // Disk errors must not abort an orderly application exit.
    }
}
