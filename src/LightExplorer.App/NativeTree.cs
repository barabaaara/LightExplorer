using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using static LightExplorer.App.ShellNative;

namespace LightExplorer.App;

// Standalone comparison surface. The production path uses the WPF tree.
internal sealed class NativeTree : HwndHost
{
    private nint parent;
    private INameSpaceTreeControl? tree;
    public int Result { get; private set; } = int.MinValue;

    protected override HandleRef BuildWindowCore(HandleRef hwndParent)
    {
        parent = CreateWindowExW(0, "STATIC", "", 0x50000000, 0, 0, 1, 1, hwndParent.Handle, 0, 0, 0);
        if (parent == 0) throw new System.ComponentModel.Win32Exception(Marshal.GetLastPInvokeError());
        try
        {
            tree = (INameSpaceTreeControl)Activator.CreateInstance(Type.GetTypeFromCLSID(
                new Guid("AE054212-3535-4430-83ED-D501AA6680E6"), throwOnError: true)!)!;
            var rect = new RectNative { Right = 1, Bottom = 1 };
            Check(tree.Initialize(parent, ref rect, 0x1 | 0x8 | 0x40 | 0x80 | 0x1000 | 0x10000 | 0x20000));
            foreach (var root in new[] { "shell:Desktop", "shell:MyComputerFolder", "shell:NetworkPlacesFolder" })
            {
                var item = Item(root);
                try { Check(tree.AppendRoot(item, 0x20, 0, 0)); }
                finally { Release(item); }
            }
            Result = 0;
        }
        catch (Exception ex) when (ex is COMException or InvalidCastException)
        {
            Result = ex.HResult;
            Release(tree);
            tree = null;
            SetWindowTextW(parent, $"Shell ツリーを初期化できません (0x{Result:X8})");
        }
        return new HandleRef(this, parent);
    }

    protected override void OnWindowPositionChanged(Rect rcBoundingBox)
    {
        base.OnWindowPositionChanged(rcBoundingBox);
        if (GetWindow(parent, 5) is var child && child != 0 && GetClientRect(parent, out var rect))
            MoveWindow(child, 0, 0, rect.Right, rect.Bottom, true);
    }

    protected override void DestroyWindowCore(HandleRef hwnd)
    {
        Release(tree);
        tree = null;
        DestroyWindow(hwnd.Handle);
        parent = 0;
    }

    [ComImport, Guid("028212A3-B627-47E9-8856-C14265554E4F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface INameSpaceTreeControl
    {
        [PreserveSig] int Initialize(nint hwnd, ref RectNative rect, uint style);
        [PreserveSig] int TreeAdvise(nint events, out uint cookie);
        [PreserveSig] int TreeUnadvise(uint cookie);
        [PreserveSig] int AppendRoot(IShellItem root, uint flags, uint style, nint filter);
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct RectNative { public int Left, Top, Right, Bottom; }

    [DllImport("user32.dll", ExactSpelling = true, CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern nint CreateWindowExW(uint extended, string cls, string title, uint style, int x, int y,
        int width, int height, nint parent, nint menu, nint instance, nint param);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool DestroyWindow(nint hwnd);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern nint GetWindow(nint hwnd, uint command);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool GetClientRect(nint hwnd, out RectNative rect);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool MoveWindow(nint hwnd, int x, int y, int w, int h, bool repaint);
    [DllImport("user32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)] private static extern bool SetWindowTextW(nint hwnd, string value);
}
