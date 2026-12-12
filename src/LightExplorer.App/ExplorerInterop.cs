using System.Runtime.InteropServices;

namespace LightExplorer.App;

internal static class ExplorerInterop
{
    internal static readonly Guid Computer = new("0AC0837C-BBF8-452A-850D-79D08E667CA7");
    internal const string ComputerLocation = "shell:MyComputerFolder";
    internal const int Abort = unchecked((int)0x80004004);

    [StructLayout(LayoutKind.Sequential)]
    internal struct ClientRect { public int Left, Top, Right, Bottom; }

    [StructLayout(LayoutKind.Sequential)]
    internal struct FolderSettings { public uint ViewMode, Flags; }

    [ComImport, Guid("DFD3B6B5-C10C-4BE9-85F6-A66969F402F6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IExplorerBrowser
    {
        [PreserveSig] int Initialize(nint owner, in ClientRect rect, in FolderSettings settings);
        [PreserveSig] int Destroy();
        [PreserveSig] int SetRect(nint deferredWindowPosition, ClientRect rect);
        [PreserveSig] int SetPropertyBag([MarshalAs(UnmanagedType.LPWStr)] string propertyBag);
        [PreserveSig] int SetEmptyText([MarshalAs(UnmanagedType.LPWStr)] string text);
        [PreserveSig] int SetFolderSettings(in FolderSettings settings);
        [PreserveSig] int Advise(IExplorerBrowserEvents events, out uint cookie);
        [PreserveSig] int Unadvise(uint cookie);
        [PreserveSig] int SetOptions(uint options);
        [PreserveSig] int GetOptions(out uint options);
        [PreserveSig] int BrowseToIDList(nint pidl, uint flags);
        [PreserveSig] int BrowseToObject(nint value, uint flags);
        [PreserveSig] int FillFromObject(nint value, uint flags);
        [PreserveSig] int RemoveAll();
        [PreserveSig] int GetCurrentView(in Guid iid, [MarshalAs(UnmanagedType.Interface)] out object view);
    }

    [ComImport, Guid("361BBDC7-E6EE-4E13-BE58-58E2240C810F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IExplorerBrowserEvents
    {
        [PreserveSig] int OnNavigationPending(nint folder);
        [PreserveSig] int OnViewCreated(nint view);
        [PreserveSig] int OnNavigationComplete(nint folder);
        [PreserveSig] int OnNavigationFailed(nint folder);
    }

    [ComImport, Guid("FC4801A3-2BA9-11CF-A229-00AA003D7352"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IObjectWithSite
    {
        [PreserveSig] int SetSite([MarshalAs(UnmanagedType.IUnknown)] object? site);
        [PreserveSig] int GetSite(in Guid iid, out nint site);
    }

    [ComImport, Guid("6D5140C1-7436-11CE-8034-00AA006009FA"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IShellServiceProvider
    {
        [PreserveSig] int QueryService(in Guid service, in Guid iid, out nint instance);
    }

    [ComImport, Guid("E07010EC-BC17-44C0-97B0-46C7C95B9EDC"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IPaneVisibility
    {
        [PreserveSig] int GetPaneState(in Guid pane, out uint state);
    }

    [ComImport, Guid("CDE725B0-CCC9-4519-917E-325D72FAB4CE"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IFolderView
    {
        [PreserveSig] int GetCurrentViewMode(out uint mode);
        [PreserveSig] int SetCurrentViewMode(uint mode);
        [PreserveSig] int GetFolder(in Guid iid, [MarshalAs(UnmanagedType.Interface)] out object folder);
        [PreserveSig] int Item(int index, out nint pidl);
        [PreserveSig] int ItemCount(uint flags, out int count);
        [PreserveSig] int Items(uint flags, in Guid iid, [MarshalAs(UnmanagedType.Interface)] out object items);
        [PreserveSig] int GetSelectionMarkedItem(out int index);
        [PreserveSig] int GetFocusedItem(out int index);
    }

    [ComImport, Guid("96E5AE6D-6AE1-4B1C-900C-C6480EAA8828"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IResultsFolder
    {
        [PreserveSig] int AddItem([MarshalAs(UnmanagedType.IUnknown)] object item);
        [PreserveSig] int AddIDList(nint pidl, out nint child);
    }

    [ComImport, Guid("000214F2-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IEnumIdList
    {
        [PreserveSig] int Next(uint count, out nint item, out uint fetched);
    }

    [ComImport, Guid("000214E3-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    internal interface IShellView
    {
        [PreserveSig] int GetWindow(out nint window);
        [PreserveSig] int ContextSensitiveHelp(int enter);
        [PreserveSig] int TranslateAccelerator(nint message);
        [PreserveSig] int EnableModeless(int enable);
        [PreserveSig] int UIActivate(uint state);
        [PreserveSig] int Refresh();
        [PreserveSig] int CreateViewWindow(nint previous, nint settings, nint browser, in ClientRect rect, out nint window);
        [PreserveSig] int DestroyViewWindow();
        [PreserveSig] int GetCurrentInfo(out FolderSettings settings);
        [PreserveSig] int AddPropertySheetPages(uint reserved, nint callback, nint parameter);
        [PreserveSig] int SaveViewState();
        [PreserveSig] int SelectItem(nint relativePidl, uint flags);
    }

    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern int SHGetKnownFolderIDList(in Guid id, uint flags, nint token, out nint pidl);
    [DllImport("shell32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    internal static extern int SHParseDisplayName(string name, nint context, out nint pidl, uint requested, out uint attributes);
    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern int SHGetNameFromIDList(nint pidl, uint format, out nint name);
    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern bool ILIsEqual(nint first, nint second);
    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern nint ILCombine(nint parent, nint child);
    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern nint ILClone(nint pidl);
    [DllImport("shell32.dll", ExactSpelling = true)]
    internal static extern nint ILFindLastID(nint pidl);
    [DllImport("user32.dll", ExactSpelling = true, CharSet = CharSet.Unicode, SetLastError = true)]
    internal static extern nint CreateWindowExW(uint extended, string cls, string name, uint style, int x, int y,
        int width, int height, nint parent, nint menu, nint instance, nint parameter);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool DestroyWindow(nint window);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool GetClientRect(nint window, out ClientRect rect);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool EnableWindow(nint window, bool enable);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool IsWindowEnabled(nint window);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern int GetWindowLongW(nint window, int index);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern nint GetAncestor(nint window, uint flag);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern nint GetFocus();
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool IsChild(nint parent, nint window);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern nint SetFocus(nint window);
    internal delegate bool EnumerateWindow(nint window, nint parameter);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern bool EnumChildWindows(nint window, EnumerateWindow callback, nint parameter);
    [DllImport("user32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    internal static extern int GetClassNameW(nint window, System.Text.StringBuilder name, int length);
}
