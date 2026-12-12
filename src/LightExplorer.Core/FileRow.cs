using System.Runtime.InteropServices;

namespace LightExplorer.Core;

public sealed record FileRow(string Parent, string Name, DateTime Modified,
    long Size, FileAttributes Attributes)
{
    public string FullPath => Path.Join(Parent, Name);
    public bool IsFolder => Attributes.HasFlag(FileAttributes.Directory);
    public string Kind => IsFolder ? "フォルダー" : Path.GetExtension(Name) is { Length: > 1 } extension
        ? extension[1..].ToUpperInvariant() : "ファイル";
    public string DisplaySize => IsFolder ? "" : $"{Size:N0} B";
    public long EstimatedBytes => 120 + 2L * (Parent.Length + Name.Length);
}

public sealed class FileRowOrder(string column, bool descending) : IComparer<FileRow>
{
    public int Compare(FileRow? x, FileRow? y)
    {
        if (x is null || y is null) return x is null ? y is null ? 0 : -1 : 1;
        if (x.IsFolder != y.IsFolder) return x.IsFolder ? -1 : 1;
        var result = column switch
        {
            "Modified" => x.Modified.CompareTo(y.Modified),
            "Kind" => StringComparer.CurrentCultureIgnoreCase.Compare(x.Kind, y.Kind),
            "Size" => x.Size.CompareTo(y.Size),
            "Parent" => StringComparer.CurrentCultureIgnoreCase.Compare(x.Parent, y.Parent),
            _ => 0
        };
        if (result == 0) result = OperatingSystem.IsWindows()
            ? StrCmpLogicalW(x.Name, y.Name)
            : StringComparer.OrdinalIgnoreCase.Compare(x.Name, y.Name);
        if (result == 0) result = StringComparer.Ordinal.Compare(x.Parent, y.Parent);
        if (result == 0) result = StringComparer.Ordinal.Compare(x.Name, y.Name);
        return descending ? -Math.Sign(result) : Math.Sign(result);
    }

    [DllImport("shlwapi.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int StrCmpLogicalW(string left, string right);
}
