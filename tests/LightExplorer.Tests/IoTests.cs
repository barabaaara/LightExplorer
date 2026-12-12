using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.Tests;

public sealed class IoTests
{
    [Theory]
    [InlineData(10, 1)]
    [InlineData(128, 1)]
    [InlineData(129, 2)]
    public async Task HybridPublishesOnlyWhenNeeded(int count, int batches)
    {
        using var fixture = new TestFolder();
        var directory = Directory.CreateDirectory(Path.Combine(fixture.Path, "hybrid")).FullName;
        for (var i = 0; i < count; i++) File.WriteAllText(Path.Combine(directory, $"f-{i}.txt"), "");
        var read = new DirectoryReader().Start(new ReadOptions(directory, HybridCount: 128, HybridMilliseconds: 5000), TestContext());
        var observed = new List<DirectoryBatch>();
        await foreach (var batch in read.Batches.ReadAllAsync(TestContext())) observed.Add(batch);
        Assert.Null((await read.Completion).Error);
        Assert.Equal(batches, observed.Count);
        Assert.Equal(count, observed.Sum(batch => batch.Rows.Length));
        Assert.Equal(batches > 1, observed[0].Provisional);
    }

    [Fact]
    public async Task HybridDeadlineCanPublishWhileEnumerationWorkerIsBlocked()
    {
        using var fixture = new TestFolder();
        var directory = Directory.CreateDirectory(Path.Combine(fixture.Path, "stalled")).FullName;
        File.WriteAllText(Path.Combine(directory, "only.txt"), "");
        var reader = new DirectoryReader().Start(new ReadOptions(directory, HybridCount: 128,
            HybridMilliseconds: 40, SimulatedStallAfter: 1, SimulatedStallMilliseconds: 900), TestContext());
        var first = await reader.Batches.ReadAsync(TestContext()).AsTask()
            .WaitAsync(TimeSpan.FromMilliseconds(600), TestContext());
        Assert.True(first.Provisional);
        Assert.Single(first.Rows);
        Assert.False(reader.Completion.IsCompleted);
        Assert.Null((await reader.Completion).Error);
    }

    [Fact]
    public async Task EnumerationUsesFirstBatchAndThenCompletes()
    {
        using var fixture = new TestFolder();
        var folder = Directory.CreateDirectory(Path.Combine(fixture.Path, "files")).FullName;
        for (var i = 0; i < 100; i++) File.WriteAllText(Path.Combine(folder, $"item-{i}.txt"), "x");
        var read = new DirectoryReader().Start(new ReadOptions(folder), TestContext());
        var sizes = new List<int>();
        await foreach (var batch in read.Batches.ReadAllAsync(TestContext()))
        {
            sizes.Add(batch.Rows.Length);
            Assert.All(batch.Rows, row => Assert.Equal(1, row.Size));
        }
        Assert.Equal(new[] { 48, 52 }, sizes);
        Assert.Null((await read.Completion).Error);
    }

    [Theory]
    [InlineData("日本語")]
    [InlineData("*.txt")]
    [InlineData("日本語?.txt")]
    public async Task SearchMatchesNamesAndExtensionInNestedFolders(string query)
    {
        using var fixture = new TestFolder();
        var folder = Directory.CreateDirectory(Path.Combine(fixture.Path, "階層", "階層2")).FullName;
        File.WriteAllText(Path.Combine(folder, "日本語1.TXT"), "");
        File.WriteAllText(Path.Combine(folder, "other.log"), "");
        var (rows, status) = await ReadAsync(new ReadOptions(fixture.Path, query), TestContext());
        Assert.Null(status.Error);
        Assert.Equal("日本語1.TXT", Assert.Single(rows).Name);
    }

    [Fact]
    public async Task DelayedRemoteLaneDoesNotBlockLocalAndCancelledReadDoesNotPublish()
    {
        using var fixture = new TestFolder();
        using var cancel = CancellationTokenSource.CreateLinkedTokenSource(TestContext());
        var reader = new DirectoryReader();
        var remote = reader.Start(new ReadOptions(fixture.Path, Network: true, SimulatedDelay: 900), cancel.Token);
        await Task.Delay(70, TestContext());
        var local = reader.Start(new ReadOptions(fixture.Path, ShowHidden: true), TestContext());
        var localBatch = await local.Batches.ReadAsync(TestContext()).AsTask()
            .WaitAsync(TimeSpan.FromMilliseconds(650), TestContext());
        Assert.Contains(localBatch.Rows, row => row.Name == FixtureLocation.MarkerName);
        Assert.False(remote.Completion.IsCompleted);
        cancel.Cancel();
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => remote.Completion);
        Assert.False(remote.Batches.TryRead(out _));
    }

    [Fact]
    public async Task SimulatedNetworkFailureHasNoRows()
    {
        using var fixture = new TestFolder();
        var (rows, status) = await ReadAsync(new ReadOptions(fixture.Path, Network: true, SimulatedFailure: true), TestContext());
        Assert.Empty(rows);
        Assert.NotNull(status.Error);
    }

    [Fact]
    public async Task DirectoryLinkIsReportedAndNotFollowed()
    {
        if (!OperatingSystem.IsWindows()) return;
        using var fixture = new TestFolder();
        var folder = Directory.CreateDirectory(Path.Combine(fixture.Path, "sub")).FullName;
        File.WriteAllText(Path.Combine(folder, "item.txt"), "");
        var link = Path.Combine(folder, "loop");
        try
        {
            Directory.CreateSymbolicLink(link, fixture.Path);
        }
        catch (IOException ex) when (ex.HResult == unchecked((int)0x80070522))
        {
            Assert.Skip("The standard token cannot create a directory symbolic link (Win32 1314).");
        }
        try
        {
            var (rows, status) = await ReadAsync(new ReadOptions(fixture.Path, "*.txt"), TestContext());
            Assert.Single(rows);
            Assert.Equal(1, status.SkippedLinks);
            Assert.False(FixtureLocation.IsFixture(link));
        }
        finally { Directory.Delete(link); }
    }

    [Fact]
    public async Task WatcherReceivesCreateRenameAndDelete()
    {
        using var fixture = new TestFolder();
        using var monitor = new DirectoryMonitor(fixture.Path);
        var old = Path.Combine(fixture.Path, "旧.txt");
        var next = Path.Combine(fixture.Path, "新.txt");
        File.WriteAllText(old, "poc");
        await WaitFor(old);
        File.Move(old, next);
        var change = await WaitFor(next);
        Assert.Contains(old, change.Paths);
        File.Delete(next);
        await WaitFor(next);

        async Task<ChangeSet> WaitFor(string path)
        {
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(TestContext());
            timeout.CancelAfter(TimeSpan.FromSeconds(4));
            while (true)
            {
                var batch = monitor.Changes.Take();
                if (batch.Paths.Contains(path)) return batch;
                await Task.Delay(20, timeout.Token);
            }
        }
    }

    private static CancellationToken TestContext() => Xunit.TestContext.Current.CancellationToken;

    private static async Task<(FileRow[] Rows, ReadResult Status)> ReadAsync(ReadOptions options, CancellationToken token)
    {
        var read = new DirectoryReader().Start(options, token);
        var values = new List<FileRow>();
        await foreach (var batch in read.Batches.ReadAllAsync(token)) values.AddRange(batch.Rows);
        return ([.. values], await read.Completion);
    }
}
