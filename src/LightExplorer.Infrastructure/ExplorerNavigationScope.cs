using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace LightExplorer.Infrastructure;

/// <summary>The explicit namespace scope of an isolated ExplorerBrowser trial.</summary>
public sealed class ExplorerNavigationScope
{
    private readonly string[] roots;
    private readonly HashSet<string> shellItems;

    private ExplorerNavigationScope(string[] roots, HashSet<string> shellItems)
    {
        this.roots = roots;
        this.shellItems = shellItems;
    }

    public int RootCount => roots.Length;
    public int ShellItemCount => shellItems.Count;

    public static bool TryCreate(IEnumerable<string> roots, IEnumerable<string> shellItems, out ExplorerNavigationScope? scope)
    {
        scope = null;
        var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var items = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var root in roots)
        {
            if (!TryFilePath(root, out var path)) return false;
            paths.Add(path);
        }
        foreach (var item in shellItems)
        {
            if (!TryNamespaceName(item, out var name)) return false;
            items.Add(name);
        }
        if (paths.Count + items.Count is 0 or > 64) return false;
        scope = new([.. paths], items);
        return true;
    }

    public bool Includes(string location) => HasShellItem(location) ||
        TryFilePath(location, out var path) && roots.Any(root => Contains(root, path));

    public bool Allows(string location)
    {
        if (HasShellItem(location)) return true;
        if (!TryFilePath(location, out var path)) return false;
        var candidates = roots.Where(root => Contains(root, path)).ToArray();
        if (candidates.Length == 0 || !Directory.Exists(path)) return false;

        var actualPath = FinalDirectoryPath(path);
        foreach (var root in candidates)
        {
            var actualRoot = FinalDirectoryPath(root);
            if (actualRoot is not null && actualPath is not null)
            {
                if (Contains(actualRoot, actualPath)) return true;
                continue;
            }
            // Some file providers do not implement normalized handle names. In that case
            // do not follow a potentially redirecting reparse point.
            if (HasOrdinaryAncestors(path)) return true;
        }
        return false;
    }

    private bool HasShellItem(string location) => TryNamespaceName(location, out var name) && shellItems.Contains(name);

    public static bool IsNamespaceName(string name) => TryNamespaceName(name, out _);

    public static bool TryNamespaceName(string? input, out string name)
    {
        name = input?.Trim() ?? "";
        if (name.StartsWith("shell:::", StringComparison.OrdinalIgnoreCase)) name = name[6..];
        return name.StartsWith("::", StringComparison.Ordinal) &&
            name.Split('\\').All(part => part.StartsWith("::", StringComparison.Ordinal) &&
                Guid.TryParseExact(part.AsSpan(2), "B", out _));
    }

    public static bool TryFilePath(string? input, out string path)
    {
        path = "";
        if (string.IsNullOrWhiteSpace(input)) return false;
        var value = input.Trim().Trim('"').Replace('/', '\\');
        // Accept only drive-absolute and UNC share paths. Win32 device names are separate.
        if (value.StartsWith(@"\\?\", StringComparison.Ordinal) ||
            value.StartsWith(@"\\.\", StringComparison.Ordinal) || !Path.IsPathFullyQualified(value) ||
            value.IndexOfAny(['?', '*', '<', '>', '|', '"']) >= 0 || value.Any(char.IsControl)) return false;
        if (value.StartsWith(@"\\", StringComparison.Ordinal))
        {
            var unc = value[2..].Split('\\');
            if (unc.Length < 2 || unc.Take(2).Any(segment => segment.Length == 0 || segment.Contains(':') ||
                segment.EndsWith('.') || segment.EndsWith(' '))) return false;
        }
        else if (value.Length < 3 || !char.IsAsciiLetter(value[0]) || value[1] != ':' || value[2] != '\\')
            return false;
        try
        {
            var fullPath = Path.GetFullPath(value);
            var root = Path.GetPathRoot(fullPath);
            if (root is null || fullPath.AsSpan(root.Length).Contains(':') ||
                fullPath[root.Length..].Split('\\').Any(part => part.EndsWith(' ') || part.EndsWith('.'))) return false;
            path = Path.TrimEndingDirectorySeparator(fullPath);
            return true;
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return false; }
    }

    private static bool Contains(string root, string path) => string.Equals(root, path, StringComparison.OrdinalIgnoreCase) ||
        path.StartsWith(Path.EndsInDirectorySeparator(root) ? root : root + '\\', StringComparison.OrdinalIgnoreCase);

    private static bool HasOrdinaryAncestors(string path)
    {
        try
        {
            for (string? current = path; current is not null; current = Path.GetDirectoryName(current))
                if (File.GetAttributes(current).HasFlag(FileAttributes.ReparsePoint)) return false;
            return true;
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex)) { return false; }
    }

    private static string? FinalDirectoryPath(string path)
    {
        const uint readAttributes = 0x80;
        const uint shareAll = 7;
        const uint openExisting = 3;
        const uint backupSemantics = 0x02000000; // Open an existing directory handle.
        using var handle = CreateFileW(path, readAttributes, shareAll, 0, openExisting, backupSemantics, 0);
        if (handle.IsInvalid) return null;
        var name = new StringBuilder(512);
        var size = GetFinalPathNameByHandleW(handle, name, (uint)name.Capacity, 0);
        if (size >= name.Capacity && size < 32768)
        {
            name.EnsureCapacity(checked((int)size + 1));
            size = GetFinalPathNameByHandleW(handle, name, (uint)name.Capacity, 0);
        }
        if (size == 0 || size >= name.Capacity) return null;
        var value = name.ToString();
        if (value.StartsWith(@"\\?\UNC\", StringComparison.OrdinalIgnoreCase)) value = @"\\" + value[8..];
        else if (value.StartsWith(@"\\?\", StringComparison.Ordinal)) value = value[4..];
        return TryFilePath(value, out var final) ? final : null;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern SafeFileHandle CreateFileW(string path, uint access, uint share, nint security,
        uint creation, uint flags, nint template);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    private static extern uint GetFinalPathNameByHandleW(SafeFileHandle handle, StringBuilder name, uint size, uint flags);
}
