using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Media.Imaging;
using LightExplorer.Core;

namespace LightExplorer.App;

internal sealed class ShellIcons : IDisposable
{
    private readonly WeightedLru<string, BitmapSource?> cache = new(1024, 8 * 1024 * 1024);
    internal void SetBudget(int mib) => cache.SetLimits(1024, mib * 1024L * 1024);
    private readonly Dictionary<string, Task<BitmapSource?>> pending = new(StringComparer.Ordinal);
    private ShellSta? worker;
    public bool Enabled { get; set; } = true;
    public int Requests { get; private set; }
    public int Hits { get; private set; }
    public int Loads { get; private set; }
    internal long RetainedBytes => cache.Bytes;
    public double ShellMilliseconds { get; private set; }
    private bool disposed;

    public async Task<BitmapSource?> GetAsync(object item, bool remote, double dpi)
    {
        if (!Enabled || disposed) return null;
        string path;
        bool folder;
        bool actual;
        if (item is FileRow row)
        {
            folder = row.IsFolder;
            var extension = Path.GetExtension(row.Name).ToLowerInvariant();
            actual = !remote && extension is ".exe" or ".lnk" or ".ico";
            path = actual ? row.FullPath : folder ? "Folder" : "file" + extension;
        }
        else if (item is TreeNode { Path: { } treePath })
        {
            folder = true;
            actual = !remote && Path.GetPathRoot(treePath) == treePath;
            path = actual ? treePath : "Folder";
        }
        else return null;

        Requests++;
        var key = $"{dpi:F2}|{actual}|{folder}|{path}";
        if (cache.TryGet(key, out var icon)) { Hits++; return icon; }
        if (pending.TryGetValue(key, out var task)) return await task;
        // A fast fling cannot enqueue a long tail of offscreen icon requests.
        if (pending.Count >= 32) return null;
        worker ??= new ShellSta("Shell icons");
        task = worker.RunAsync(() => ShellNative.Icon(path, folder, !actual));
        pending.Add(key, task);
        try
        {
            var start = Stopwatch.GetTimestamp();
            icon = await task;
            if (disposed) return null;
            Loads++;
            ShellMilliseconds += Stopwatch.GetElapsedTime(start).TotalMilliseconds;
            cache.Put(key, icon, icon is null ? 128 : 256 + 4L * icon.PixelWidth * icon.PixelHeight + key.Length * 2);
            return icon;
        }
        catch (Exception ex) when (ex is COMException or OperationCanceledException or ArgumentException) { return null; }
        finally { pending.Remove(key); }
    }

    public void Dispose()
    {
        disposed = true;
        worker?.Dispose();
    }
}
