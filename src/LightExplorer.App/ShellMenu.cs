using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Interop;
using static LightExplorer.App.ShellNative;

namespace LightExplorer.App;

internal static class ShellMenu
{
    public static int Show(HwndSource owner, string folder, string[] selection, int x, int y, bool display = true)
    {
        var parentId = typeof(IShellFolder).GUID;
        var menuId = typeof(IContextMenu).GUID;
        IShellFolder? parent = null;
        object? ui = null;
        nint absoluteFolder = 0;
        var absoluteItems = new List<nint>();
        var relativeItems = new List<nint>();
        nint popup = 0;
        try
        {
            if (selection.Length == 0)
            {
                Check(SHParseDisplayName(folder, 0, out absoluteFolder, 0, out _));
                Check(SHGetDesktopFolder(out var desktop));
                try
                {
                    Check(desktop.BindToObject(absoluteFolder, 0, in parentId, out var bound));
                    parent = (IShellFolder)bound;
                }
                finally { Release(desktop); }
                Check(parent.CreateViewObject(owner.Handle, in menuId, out ui));
            }
            else
            {
                if (selection.Any(item => !string.Equals(Path.GetDirectoryName(item), folder, StringComparison.Ordinal)))
                    throw new NotSupportedException("Selected items have different parents.");
                foreach (var path in selection)
                {
                    Check(SHParseDisplayName(path, 0, out var item, 0, out _));
                    absoluteItems.Add(item);
                    Check(SHBindToParent(item, in parentId, out var itemParent, out var relative));
                    if (parent is null) parent = itemParent;
                    else Release(itemParent);
                    relativeItems.Add(relative);
                }
                Check(parent!.GetUIObjectOf(owner.Handle, (uint)relativeItems.Count, relativeItems.ToArray(), in menuId, 0, out ui));
            }
            var menu = (IContextMenu)ui;
            popup = CreatePopupMenu();
            if (popup == 0) throw new System.ComponentModel.Win32Exception(Marshal.GetLastPInvokeError());
            const uint first = 1;
            var query = menu.QueryContextMenu(popup, 0, first, 0x6fff, 0);
            Check(query);
            var allocated = query & 0xffff;
            if (!display) return allocated;
            var menu3 = menu as IContextMenu3;
            var menu2 = menu as IContextMenu2;
            nint Forward(nint hwnd, int message, nint wp, nint lp, ref bool handled)
            {
                if (message is not (0x117 or 0x2B or 0x2C or 0x120)) return 0;
                if (menu3 is not null && menu3.HandleMenuMsg2((uint)message, wp, lp, out var result) == 0)
                { handled = true; return result; }
                if (menu2 is not null && message != 0x120 && menu2.HandleMenuMsg((uint)message, wp, lp) == 0) handled = true;
                return 0;
            }
            owner.AddHook(Forward);
            uint selected;
            try { selected = TrackPopupMenuEx(popup, 0x0102, x, y, owner.Handle, 0); }
            finally { owner.RemoveHook(Forward); }
            if (selected == 0) return allocated;
            var command = new InvokeCommand
            {
                Size = (uint)Marshal.SizeOf<InvokeCommand>(), Window = owner.Handle,
                Verb = (nint)(selected - first), Show = 1
            };
            Check(menu.InvokeCommand(ref command));
            return allocated;
        }
        finally
        {
            if (popup != 0) DestroyMenu(popup);
            Release(ui);
            Release(parent);
            Marshal.FreeCoTaskMem(absoluteFolder);
            foreach (var item in absoluteItems) Marshal.FreeCoTaskMem(item);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct InvokeCommand
    {
        public uint Size, Mask;
        public nint Window, Verb, Parameters, Directory;
        public int Show;
        public uint HotKey;
        public nint Icon;
    }

    [ComImport, Guid("000214E6-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IShellFolder
    {
        [PreserveSig] int ParseDisplayName(nint hwnd, nint context, nint name, nint eaten, nint pidl, nint attributes);
        [PreserveSig] int EnumObjects(nint hwnd, uint flags, out nint enumerator);
        [PreserveSig] int BindToObject(nint pidl, nint context, in Guid id, [MarshalAs(UnmanagedType.Interface)] out object folder);
        [PreserveSig] int BindToStorage(nint pidl, nint context, in Guid id, out nint storage);
        [PreserveSig] int CompareIDs(nint flags, nint a, nint b);
        [PreserveSig] int CreateViewObject(nint hwnd, in Guid id, [MarshalAs(UnmanagedType.Interface)] out object view);
        [PreserveSig] int GetAttributesOf(uint count, nint pidls, ref uint attributes);
        [PreserveSig] int GetUIObjectOf(nint hwnd, uint count, [MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 1)] nint[] pidls,
            in Guid id, nint reserved, [MarshalAs(UnmanagedType.Interface)] out object view);
    }

    [ComImport, Guid("000214E4-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IContextMenu
    {
        [PreserveSig] int QueryContextMenu(nint menu, uint index, uint first, uint last, uint flags);
        [PreserveSig] int InvokeCommand(ref InvokeCommand command);
        [PreserveSig] int GetCommandString(nuint id, uint flags, nint reserved, nint name, uint length);
    }

    [ComImport, Guid("000214F4-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IContextMenu2 : IContextMenu
    {
        [PreserveSig] new int QueryContextMenu(nint menu, uint index, uint first, uint last, uint flags);
        [PreserveSig] new int InvokeCommand(ref InvokeCommand command);
        [PreserveSig] new int GetCommandString(nuint id, uint flags, nint reserved, nint name, uint length);
        [PreserveSig] int HandleMenuMsg(uint message, nint wParam, nint lParam);
    }

    [ComImport, Guid("BCFCE0A0-EC17-11D0-8D10-00A0C90F2719"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IContextMenu3 : IContextMenu2
    {
        [PreserveSig] new int QueryContextMenu(nint menu, uint index, uint first, uint last, uint flags);
        [PreserveSig] new int InvokeCommand(ref InvokeCommand command);
        [PreserveSig] new int GetCommandString(nuint id, uint flags, nint reserved, nint name, uint length);
        [PreserveSig] new int HandleMenuMsg(uint message, nint wParam, nint lParam);
        [PreserveSig] int HandleMenuMsg2(uint message, nint wParam, nint lParam, out nint result);
    }

    [DllImport("shell32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int SHParseDisplayName(string path, nint context, out nint pidl, uint mask, out uint attributes);
    [DllImport("shell32.dll", ExactSpelling = true)]
    private static extern int SHBindToParent(nint pidl, in Guid id, out IShellFolder folder, out nint relative);
    [DllImport("shell32.dll", ExactSpelling = true)]
    private static extern int SHGetDesktopFolder(out IShellFolder desktop);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] private static extern nint CreatePopupMenu();
    [DllImport("user32.dll", ExactSpelling = true)] private static extern bool DestroyMenu(nint menu);
    [DllImport("user32.dll", ExactSpelling = true)] private static extern uint TrackPopupMenuEx(nint menu, uint flags, int x, int y, nint hwnd, nint parameters);
}
