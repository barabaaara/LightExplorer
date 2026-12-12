using System.IO.Enumeration;
using System.Threading.Channels;
using LightExplorer.Core;

namespace LightExplorer.Infrastructure;

public sealed record ReadOptions(string Path, string Query = "", bool ShowHidden = false,
    bool Progressive = true, bool Network = false, int SimulatedDelay = 0, bool SimulatedFailure = false,
    int HybridCount = 0, int HybridMilliseconds = 40, int SimulatedStallAfter = 0, int SimulatedStallMilliseconds = 0);
public sealed record ReadResult(int Unreadable, int SkippedLinks, bool Capped, string? Error);
public sealed record DirectoryBatch(FileRow[] Rows, bool Provisional);
public sealed record DirectoryRead(ChannelReader<DirectoryBatch> Batches, Task<ReadResult> Completion);

public sealed class DirectoryReader
{
    private readonly SemaphoreSlim local = new(1);
    private readonly SemaphoreSlim remote = new(1);
    private static readonly EnumerationOptions Enumeration = new() { AttributesToSkip = 0, IgnoreInaccessible = false };

    public async Task<T> RunIoAsync<T>(bool network, Func<T> action, CancellationToken token)
    {
        var slot = network ? remote : local;
        await slot.WaitAsync(token).ConfigureAwait(false);
        try { return await Task.Run(action, token).ConfigureAwait(false); }
        finally { slot.Release(); }
    }

    public DirectoryRead Start(ReadOptions options, CancellationToken token)
    {
        var channel = Channel.CreateBounded<DirectoryBatch>(4);
        var task = Task.Run(async () =>
        {
            var slot = options.Network ? remote : local;
            var acquired = false;
            try
            {
                await slot.WaitAsync(token).ConfigureAwait(false);
                acquired = true;
                if (options.SimulatedDelay > 0)
                {
                    // Deliberately uninterruptible, like a blocked synchronous SMB call.
                    Thread.Sleep(options.SimulatedDelay);
                    token.ThrowIfCancellationRequested();
                }
                if (options.SimulatedFailure) return new ReadResult(0, 0, false, "接続エラー（疑似）");
                return await ProduceAsync(options, channel.Writer, token).ConfigureAwait(false);
            }
            catch (Exception ex) when (IsDirectoryError(ex)) { return new ReadResult(0, 0, false, Describe(ex)); }
            finally
            {
                if (acquired) slot.Release();
                channel.Writer.TryComplete();
            }
        });
        return new DirectoryRead(channel.Reader, task);
    }

    private static async Task<ReadResult> ProduceAsync(ReadOptions options, ChannelWriter<DirectoryBatch> writer,
        CancellationToken token)
    {
        var searching = options.Query.Length != 0;
        var wildcard = options.Query.AsSpan().IndexOfAny('*', '?') >= 0;
        var pending = new Stack<FileRow>();
        var rows = new List<FileRow>();
        var folder = options.Path;
        var unreadable = 0;
        var skipped = 0;
        var matched = 0;
        long bytes = 0;
        var capped = false;
        var batchSize = 48;
        // This is the only writer before the initial decision, with an empty channel.
        // The timer can publish accumulated rows while MoveNext is blocked.
        var first = options.Progressive && options.HybridCount > 0
            ? new FirstBatch(writer, options.HybridCount, options.HybridMilliseconds, token) : null;
        using var firstLifetime = first;
        var streamed = false;
        while (true)
        {
            token.ThrowIfCancellationRequested();
            try
            {
                foreach (var row in Enumerate(folder, options.ShowHidden))
                {
                    token.ThrowIfCancellationRequested();
                    if (searching && row.IsFolder)
                    {
                        if ((row.Attributes & FileAttributes.ReparsePoint) != 0) skipped++;
                        else if (pending.Count < 20_000) pending.Push(row);
                        else { capped = true; break; }
                    }

                    if (searching && !(wildcard
                        ? FileSystemName.MatchesSimpleExpression(options.Query, row.Name)
                        : row.Name.Contains(options.Query, StringComparison.OrdinalIgnoreCase))) continue;

                    bytes += row.EstimatedBytes;
                    if (searching && (matched == 20_000 || bytes > 16 * 1024 * 1024))
                    {
                        capped = true;
                        break;
                    }

                    matched++;
                    if (first is { Published: false } && first.TryBuffer(row))
                    {
                        if (matched == options.SimulatedStallAfter && options.SimulatedStallMilliseconds > 0)
                            Thread.Sleep(options.SimulatedStallMilliseconds);
                        continue;
                    }
                    if (first is not null) batchSize = 256;
                    rows.Add(row);
                    if (options.Progressive && rows.Count >= batchSize)
                    {
                        await writer.WriteAsync(new DirectoryBatch(rows.ToArray(), true), token).ConfigureAwait(false);
                        rows.Clear();
                        batchSize = 256;
                        streamed = true;
                    }
                }
            }
            catch (Exception ex) when (IsDirectoryError(ex))
            {
                if (!searching || folder == options.Path) throw;
                unreadable++;
            }
            if (capped) break;
            string? next = null;
            while (pending.TryPop(out var child))
            {
                token.ThrowIfCancellationRequested();
                // Re-check at traversal time so a directory replaced with a link is skipped.
                try
                {
                    if ((File.GetAttributes(child.FullPath) & FileAttributes.ReparsePoint) != 0) { skipped++; continue; }
                    next = child.FullPath;
                    break;
                }
                catch (Exception ex) when (IsDirectoryError(ex)) { unreadable++; }
            }
            if (next is null) break;
            folder = next;
        }

        var terminal = first?.Finish();
        if (terminal is { Length: > 0 }) await writer.WriteAsync(new DirectoryBatch(terminal, false), token).ConfigureAwait(false);
        if (rows.Count > 0)
            await writer.WriteAsync(new DirectoryBatch(rows.ToArray(), streamed || first?.Published == true), token).ConfigureAwait(false);
        return new ReadResult(unreadable, skipped, capped, null);
    }

    private sealed class FirstBatch : IDisposable
    {
        private readonly object gate = new();
        private readonly List<FileRow> rows = [];
        private readonly ChannelWriter<DirectoryBatch> writer;
        private readonly int size;
        private readonly CancellationToken token;
        private readonly Timer timer;
        private bool expired;
        private bool finished;
        private volatile bool published;
        public bool Published => published;

        internal FirstBatch(ChannelWriter<DirectoryBatch> writer, int size, int milliseconds, CancellationToken token)
        {
            this.writer = writer;
            this.size = size;
            this.token = token;
            timer = new Timer(_ =>
            {
                lock (gate)
                {
                    expired = true;
                    if (!finished && !token.IsCancellationRequested && !Published && rows.Count > 0) Publish();
                }
            }, null, milliseconds, Timeout.Infinite);
        }

        public bool TryBuffer(FileRow row)
        {
            lock (gate)
            {
                if (Published) return false;
                if (rows.Count == size)
                {
                    Publish();
                    return false;
                }
                rows.Add(row);
                if (expired) Publish();
                return true;
            }
        }

        private void Publish()
        {
            published = writer.TryWrite(new DirectoryBatch(rows.ToArray(), true));
            rows.Clear();
        }

        public FileRow[] Finish()
        {
            lock (gate)
            {
                finished = true;
                return rows.ToArray();
            }
        }

        public void Dispose()
        {
            lock (gate) finished = true;
            timer.Dispose();
        }
    }

    public static IEnumerable<FileRow> Enumerate(string path, bool showHidden) =>
        new FileSystemEnumerable<FileRow>(path, (ref FileSystemEntry entry) =>
            new FileRow(path, entry.FileName.ToString(),
                entry.LastWriteTimeUtc.LocalDateTime, entry.IsDirectory ? 0 : entry.Length, entry.Attributes),
            Enumeration)
        {
            ShouldIncludePredicate = (ref FileSystemEntry entry) => showHidden ||
                (entry.Attributes & (FileAttributes.Hidden | FileAttributes.System)) == 0
        };

    public static FileRow? ReadOne(string path, bool showHidden)
    {
        try
        {
            var attributes = File.GetAttributes(path);
            if (!showHidden && (attributes & (FileAttributes.Hidden | FileAttributes.System)) != 0) return null;
            var directory = attributes.HasFlag(FileAttributes.Directory);
            var info = new FileInfo(path);
            return new FileRow(Path.GetDirectoryName(path)!, info.Name, info.LastWriteTime,
                directory ? 0 : info.Length, attributes);
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { return null; }
    }

    public static bool IsDirectoryError(Exception ex) =>
        ex is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException;

    public static string Describe(Exception ex) => ex switch
    {
        UnauthorizedAccessException => "アクセスが拒否されました",
        DirectoryNotFoundException => "フォルダーが見つからないか、接続が切断されました",
        IOException => $"I/O エラー (0x{ex.HResult:X8})",
        _ => "パスを開けません"
    };
}
