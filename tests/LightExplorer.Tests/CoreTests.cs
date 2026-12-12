using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.Tests;

public sealed class CoreTests
{
    [Fact]
    public void CachePressureTrimsOnceAndWaitsForSixtySecondsToRestore()
    {
        var policy = new CachePressurePolicy();
        Assert.Equal(CachePressurePolicy.Change.None, policy.Observe(TimeSpan.Zero, 151_000_000, false));
        Assert.Equal(CachePressurePolicy.Change.Trim, policy.Observe(TimeSpan.FromSeconds(30), 151_000_000, false));
        Assert.Equal(CachePressurePolicy.Change.None, policy.Observe(TimeSpan.FromSeconds(40), 151_000_000, true));
        Assert.Equal(CachePressurePolicy.Change.None, policy.Observe(TimeSpan.FromSeconds(50), 149_000_000, false));
        Assert.Equal(CachePressurePolicy.Change.None, policy.Observe(TimeSpan.FromSeconds(109), 149_000_000, false));
        Assert.Equal(CachePressurePolicy.Change.Restore, policy.Observe(TimeSpan.FromSeconds(110), 149_000_000, false));
    }

    [Fact]
    public void ChangingCacheBudgetKeepsMostRecentEntry()
    {
        var cache = new WeightedLru<int, string>(3, 30);
        cache.Put(1, "one", 10);
        cache.Put(2, "two", 10);
        Assert.True(cache.TryGet(1, out _));
        cache.SetLimits(1, 10);
        Assert.True(cache.TryGet(1, out _));
        Assert.False(cache.TryGet(2, out _));
        Assert.Equal(10, cache.Bytes);
    }

    [Fact]
    public void OlderSettingsSessionCannotOverwriteNewerSession()
    {
        using var fixture = new TestFolder();
        var path = Path.Combine(fixture.Path, "settings-race.json");
        var first = new SettingsStore(path);
        var second = new SettingsStore(path);
        var state = new SavedSession(1, 0, [], false, 720, 480, 222, [], []);
        first.Save(state);
        var a = first.LoadWithRevision();
        var b = second.LoadWithRevision();
        Assert.True(first.SaveIfUnchanged(state with { Width = 800 }, a.Revision));
        Assert.False(second.SaveIfUnchanged(state with { Width = 900 }, b.Revision));
        Assert.Equal(800, first.Load()!.Width);
    }

    [Fact]
    public void TabHistoryIsIndependentAndTruncatesForwardHistory()
    {
        var first = new TabState(@"C:\first");
        var other = new TabState(@"C:\other");
        first.Navigate(@"C:\middle");
        first.Navigate(@"C:\last");
        Assert.True(first.Travel(-1));
        first.Query = "old";
        first.ScrollOffset = 200;
        first.Selection = [@"C:\middle\file.txt"];
        first.Navigate(@"C:\new");
        Assert.False(first.CanForward);
        Assert.Equal("", first.Query);
        Assert.Empty(first.Selection);
        Assert.Equal(0, first.ScrollOffset);
        Assert.True(first.Travel(-1));
        Assert.Equal(@"C:\middle", first.Path);
        Assert.Equal(@"C:\other", other.Path);
        Assert.False(other.CanBack);
    }

    [Fact]
    public void LruRefreshesRecencyAndEnforcesBothLimits()
    {
        var cache = new WeightedLru<int, string>(2, 8);
        cache.Put(1, "a", 3);
        cache.Put(2, "b", 3);
        Assert.True(cache.TryGet(1, out _));
        cache.Put(3, "c", 4);
        Assert.False(cache.TryGet(2, out _));
        Assert.Equal(7, cache.Bytes);
        cache.Put(1, "a+", 6);
        Assert.False(cache.TryGet(3, out _));
        cache.Put(4, "too heavy", 9);
        Assert.False(cache.TryGet(4, out _));
        cache.Remove(1);
        Assert.Equal(0, cache.Count);
        Assert.Equal(0, cache.Bytes);
    }

    [Fact]
    public void CancellingGenerationRejectsOldResultsAndRetainsLatest()
    {
        using var request = new ViewRequest();
        var old = request.Begin();
        var newer = request.Begin();
        Assert.True(old.Token.IsCancellationRequested);
        Assert.False(request.IsCurrent(old.Generation));
        Assert.True(request.IsCurrent(newer.Generation));
        request.Cancel();
        Assert.False(request.IsCurrent(newer.Generation));
    }

    [Fact]
    public void ChangeBufferCoalescesRenameAndExcessEvents()
    {
        var buffer = new ChangeBuffer();
        buffer.Add("new", "old");
        buffer.Add("new");
        Assert.Equal(new[] { "new", "old" }, buffer.Take().Paths.Order());
        for (var i = 0; i < 513; i++) buffer.Add(i.ToString());
        Assert.True(buffer.Take().Reload);
        Assert.Empty(buffer.Take().Paths);
        buffer.Overflow();
        Assert.True(buffer.Take().Reload);
    }

    [Fact]
    public void SettingsReplaceAndRecoverFromBrokenPrimary()
    {
        using var fixture = new TestFolder();
        var path = Path.Combine(fixture.Path, "settings.json");
        var store = new SettingsStore(path);
        var first = new SavedSession(1, 0, [new SavedTab(fixture.Path, true, "日本語", "#FF336699", "Name", false)],
            false, 900, 700, 220, [35, 200], []);
        store.Save(first);
        store.Save(first with { Width = 1000 });
        Assert.Equal(1000, store.Load()?.Width);
        File.WriteAllText(path, "{");
        var backup = Assert.IsType<SavedSession>(store.Load());
        Assert.Equal(900, backup.Width);
        Assert.Equal(first.Tabs, backup.Tabs);
    }

    [Fact]
    public void FixtureValidationRejectsSiblingsInvalidMarkerAndParent()
    {
        using var fixture = new TestFolder();
        Assert.True(FixtureLocation.IsFixture(fixture.Path));
        Assert.False(FixtureLocation.IsFixture(FixtureLocation.BasePath));
        Assert.False(FixtureLocation.IsFixture(fixture.Path + "-copy"));
        File.WriteAllText(Path.Combine(fixture.Path, FixtureLocation.MarkerName), "wrong");
        Assert.False(FixtureLocation.IsFixture(fixture.Path));
    }
}

internal sealed class TestFolder : IDisposable
{
    private readonly string id = Guid.NewGuid().ToString("N");
    public string Path { get; }

    public TestFolder()
    {
        Path = System.IO.Path.Combine(FixtureLocation.BasePath, id);
        Directory.CreateDirectory(Path);
        File.WriteAllText(System.IO.Path.Combine(Path, FixtureLocation.MarkerName), id);
        if (!FixtureLocation.IsFixture(Path)) throw new InvalidOperationException("Fixture path is not isolated.");
    }

    public void Dispose()
    {
        if (System.IO.Path.GetDirectoryName(Path) == FixtureLocation.BasePath && System.IO.Path.GetFileName(Path) == id)
            Directory.Delete(Path, recursive: true);
    }
}
