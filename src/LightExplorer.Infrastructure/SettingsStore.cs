using System.Text.Json;
using System.Security.Cryptography;

namespace LightExplorer.Infrastructure;

public sealed record SavedTab(string Path, bool Pinned, string Group, string Color, string Sort, bool Descending);
public sealed record SavedSession(int Version, int Selected, SavedTab[] Tabs, bool ShowHidden, double Width,
    double Height, double TreeWidth, double[] Columns, string[] Favorites, bool Restore = true);

public sealed class SettingsStore(string path)
{
    private const int MaxBytes = 1024 * 1024;
    private const string Missing = "missing";

    public SavedSession? Load() => LoadWithRevision().Session;

    public (SavedSession? Session, string? Revision) LoadWithRevision()
    {
        var (primary, revision) = Read(path);
        return (Decode(primary) ?? Decode(Read(path + ".bak").Bytes), revision);
    }

    // Call under the same inter-process lock used for the atomic replacement.
    public bool SaveIfUnchanged(SavedSession data, string? expectedRevision)
    {
        if (expectedRevision is null || !string.Equals(Read(path).Revision, expectedRevision, StringComparison.Ordinal))
            return false;
        Save(data);
        return true;
    }

    private static (byte[]? Bytes, string? Revision) Read(string candidate)
    {
        try
        {
            using var input = new FileStream(candidate, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
            var length = input.Length;
            if (length > MaxBytes) return (null, null);
            var bytes = new byte[(int)length];
            input.ReadExactly(bytes);
            return (bytes, Convert.ToHexString(SHA256.HashData(bytes)));
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException) { return (null, Missing); }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return (null, null); }
    }

    private static SavedSession? Decode(byte[]? bytes)
    {
        if (bytes is null) return null;
        try
        {
            var data = JsonSerializer.Deserialize<SavedSession>(bytes);
            if (data is { Version: 1, Tabs: not null, Columns: not null, Favorites: not null }) return data;
        }
        catch (JsonException) { }
        return null;
    }

    public void Save(SavedSession data)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        var temporary = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            using (var output = new FileStream(temporary, FileMode.CreateNew))
            {
                JsonSerializer.Serialize(output, data);
                output.Flush(flushToDisk: true);
            }
            if (File.Exists(path)) File.Replace(temporary, path, path + ".bak");
            else File.Move(temporary, path);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}
