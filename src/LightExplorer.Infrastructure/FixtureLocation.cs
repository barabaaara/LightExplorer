namespace LightExplorer.Infrastructure;

public static class FixtureLocation
{
    public static string BasePath => Path.GetFullPath(Path.Combine(Path.GetTempPath(), "LightExplorer.PoC"));
    public const string MarkerName = ".light-explorer-fixture";

    public static bool IsFixture(string path)
    {
        try
        {
            var full = Path.GetFullPath(path);
            var prefix = BasePath + Path.DirectorySeparatorChar;
            if (!full.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)) return false;
            var relative = full[prefix.Length..];
            var identifier = relative.Split(Path.DirectorySeparatorChar)[0];
            if (!Guid.TryParseExact(identifier, "N", out _)) return false;
            var root = Path.Combine(BasePath, identifier);
            var marker = Path.Combine(root, MarkerName);
            var attributes = File.GetAttributes(marker);
            if ((attributes & (FileAttributes.Directory | FileAttributes.ReparsePoint)) != 0 ||
                new FileInfo(marker).Length != 32) return false;
            for (string? cursor = full; cursor is not null; cursor = Path.GetDirectoryName(cursor))
                if (File.GetAttributes(cursor).HasFlag(FileAttributes.ReparsePoint)) return false;
            return File.ReadAllText(marker) == identifier;
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return false; }
    }
}
