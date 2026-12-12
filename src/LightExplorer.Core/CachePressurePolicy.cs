namespace LightExplorer.Core;

public sealed class CachePressurePolicy
{
    public enum Change { None, Trim, Restore }
    private TimeSpan? highSince;
    private TimeSpan? recoverySince;
    private bool trimmed;

    public Change Observe(TimeSpan elapsed, long workingSet, bool systemPressure)
    {
        var overBudget = workingSet > 150_000_000;
        highSince = overBudget ? highSince ?? elapsed : null;
        var high = systemPressure || highSince is { } start && elapsed - start >= TimeSpan.FromSeconds(30);
        if (high)
        {
            recoverySince = null;
            if (trimmed) return Change.None;
            trimmed = true;
            return Change.Trim;
        }
        if (!trimmed || overBudget) { recoverySince = null; return Change.None; }
        recoverySince ??= elapsed;
        if (elapsed - recoverySince < TimeSpan.FromSeconds(60)) return Change.None;
        recoverySince = null;
        trimmed = false;
        return Change.Restore;
    }
}
