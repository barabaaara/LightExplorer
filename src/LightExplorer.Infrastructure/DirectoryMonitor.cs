namespace LightExplorer.Infrastructure;

public sealed record ChangeSet(string[] Paths, bool Reload);

public sealed class ChangeBuffer
{
    private readonly HashSet<string> paths = new(StringComparer.Ordinal);
    private bool reload;
    private readonly object gate = new();

    public void Add(string path, string? oldPath = null)
    {
        lock (gate)
        {
            if (reload) return;
            paths.Add(path);
            if (oldPath is not null) paths.Add(oldPath);
            if (paths.Count > 512) Overflow();
        }
    }

    public void Overflow()
    {
        lock (gate)
        {
            paths.Clear();
            reload = true;
        }
    }

    public ChangeSet Take()
    {
        lock (gate)
        {
            var result = new ChangeSet([.. paths], reload);
            paths.Clear();
            reload = false;
            return result;
        }
    }
}

public sealed class DirectoryMonitor : IDisposable
{
    private readonly FileSystemWatcher watcher;
    public ChangeBuffer Changes { get; } = new();

    public DirectoryMonitor(string folder)
    {
        watcher = new FileSystemWatcher(folder)
        {
            NotifyFilter = NotifyFilters.FileName | NotifyFilters.DirectoryName | NotifyFilters.LastWrite | NotifyFilters.Size
        };
        watcher.Created += OnChange;
        watcher.Deleted += OnChange;
        watcher.Changed += OnChange;
        watcher.Renamed += (_, e) => Changes.Add(e.FullPath, e.OldFullPath);
        watcher.Error += (_, _) => Changes.Overflow();
        try { watcher.EnableRaisingEvents = true; }
        catch { watcher.Dispose(); throw; }
    }

    private void OnChange(object sender, FileSystemEventArgs e) => Changes.Add(e.FullPath);
    public void Dispose() => watcher.Dispose();
}
