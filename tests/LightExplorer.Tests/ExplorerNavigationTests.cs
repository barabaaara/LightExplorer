using LightExplorer.Infrastructure;

namespace LightExplorer.Tests;

public sealed class ExplorerNavigationTests
{
    [Fact]
    public void ApprovesOnlyTheNamedRootAndItsDescendants()
    {
        using var fixture = new TestFolder();
        var approved = Directory.CreateDirectory(Path.Combine(fixture.Path, "approved")).FullName;
        var nested = Directory.CreateDirectory(Path.Combine(approved, "sub")).FullName;
        var sibling = Directory.CreateDirectory(Path.Combine(fixture.Path, "approved-other")).FullName;
        Assert.True(ExplorerNavigationScope.TryCreate([approved], [], out var scope));
        Assert.True(scope!.Allows(approved));
        Assert.True(scope.Allows(nested));
        Assert.False(scope.Includes(sibling));
        Assert.False(scope.Includes(Path.Combine(approved, "..", "approved-other")));
        Assert.False(scope.Allows(Path.Combine(approved, "missing")));
    }

    [Fact]
    public void UncAndVirtualApprovalsAreSeparateAndExactWhereRequired()
    {
        const string share = @"\\server\share";
        const string virtualItem = "::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}";
        Assert.True(ExplorerNavigationScope.TryCreate([share], [virtualItem], out var scope));
        Assert.True(scope!.Includes(share + @"\nested"));
        Assert.False(scope.Includes(@"\\server\share-other"));
        Assert.False(scope.Includes(@"\\server"));
        Assert.True(scope.Includes(virtualItem));
        Assert.True(scope.Includes("shell:" + virtualItem));
        Assert.False(scope.Includes(virtualItem + @"\::{00000000-0000-0000-0000-000000000001}"));
    }

    [Theory]
    [InlineData(@"C:relative")]
    [InlineData(@"\\?\C:\device")]
    [InlineData(@"\\.\C:\device")]
    [InlineData(@"C:\approved\file:alternate")]
    [InlineData(@"\\server")]
    [InlineData(@"\\server\share:alternate")]
    [InlineData("shell:Downloads")]
    public void RefusesNonAbsoluteOrAmbiguousFileRoots(string input)
    {
        Assert.False(ExplorerNavigationScope.TryCreate([input], [], out _));
    }

    [Fact]
    public void RejectsAFileSystemLinkEscapingTheApprovedRoot()
    {
        using var fixture = new TestFolder();
        var approved = Directory.CreateDirectory(Path.Combine(fixture.Path, "approval")).FullName;
        var outside = Directory.CreateDirectory(Path.Combine(fixture.Path, "outside")).FullName;
        var link = Path.Combine(approved, "outside-link");
        try { Directory.CreateSymbolicLink(link, outside); }
        catch (IOException ex) when ((ex.HResult & 0xffff) == 1314)
        {
            Assert.Skip("The standard token cannot create a directory symbolic link (Win32 1314).");
        }
        try
        {
            Assert.True(ExplorerNavigationScope.TryCreate([approved], [], out var scope));
            Assert.True(scope!.Includes(link));
            Assert.False(scope.Allows(link));
        }
        finally { Directory.Delete(link); }
    }
}
