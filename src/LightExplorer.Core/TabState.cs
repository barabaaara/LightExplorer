using CommunityToolkit.Mvvm.ComponentModel;

namespace LightExplorer.Core;

public sealed partial class TabState : ObservableObject
{
    private static int nextDiagnosticId;
    private readonly List<string> history = [];
    private int position;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Title))]
    private string path;
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Title))]
    private string? shellDisplayName;
    [ObservableProperty] private bool pinned;
    [ObservableProperty] private string group = "";
    [ObservableProperty] private string color = "#00000000";

    public string Title => Path == "shell:MyComputerFolder" ? "PC" : ShellDisplayName ??
        (
        System.IO.Path.GetFileName(System.IO.Path.TrimEndingDirectorySeparator(Path)) is { Length: > 0 } name
        ? name : Path);
    public string Query { get; set; } = "";
    public double ScrollOffset { get; set; }
    public string[] Selection { get; set; } = [];
    public string Sort { get; set; } = "Name";
    public bool Descending { get; set; }
    public bool CanBack => position > 0;
    public bool CanForward => position < history.Count - 1;
    public int DiagnosticId { get; } = Interlocked.Increment(ref nextDiagnosticId);

    public TabState(string initial)
    {
        path = initial;
        history.Add(initial);
    }

    public void Navigate(string destination)
    {
        if (Path == destination) return;
        history.RemoveRange(position + 1, history.Count - position - 1);
        history.Add(destination);
        if (history.Count > 100) history.RemoveAt(0);
        position = history.Count - 1;
        ResetView(destination);
    }

    public bool Travel(int direction)
    {
        var destination = PeekTravel(direction);
        if (destination is null) return false;
        position += direction;
        ResetView(destination);
        return true;
    }

    public string? PeekTravel(int direction)
    {
        var next = position + direction;
        return next >= 0 && next < history.Count ? history[next] : null;
    }

    private void ResetView(string destination)
    {
        ShellDisplayName = null;
        Path = destination;
        Query = "";
        ScrollOffset = 0;
        Selection = [];
    }
}

// Scoped to the shared view and accessed exclusively by its owning dispatcher.
public sealed class ViewRequest : IDisposable
{
    private CancellationTokenSource? current;
    public long Generation { get; private set; }

    public (long Generation, CancellationToken Token) Begin()
    {
        Cancel();
        current = new CancellationTokenSource();
        return (Generation, current.Token);
    }

    public bool IsCurrent(long generation) => generation == Generation;
    public void Cancel()
    {
        var previous = current;
        current = null;
        Generation++;
        previous?.Cancel();
        previous?.Dispose();
    }

    public void Dispose() => Cancel();
}
