using System.Runtime.InteropServices;

namespace LightExplorer.App;

internal static partial class ShellNative
{
    internal static IShellItem Item(string path)
    {
        var id = typeof(IShellItem).GUID;
        Check(SHCreateItemFromParsingName(path, 0, in id, out var item));
        return item;
    }

    internal static void Check(int hr) => Marshal.ThrowExceptionForHR(hr, new IntPtr(-1));

    internal static void Release(object? owned)
    {
        if (owned is not null && Marshal.IsComObject(owned)) Marshal.ReleaseComObject(owned);
    }

    [DllImport("shell32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int SHCreateItemFromParsingName(string path, nint bind, in Guid id, out IShellItem item);

    [ComImport, Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IShellItem { }
}
