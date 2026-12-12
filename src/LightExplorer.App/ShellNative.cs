using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Interop;
using System.Windows.Media.Imaging;
using System.Windows;

namespace LightExplorer.App;

internal static partial class ShellNative
{
    [StructLayout(LayoutKind.Sequential)]
    internal struct SystemMemory
    {
        public uint Length, Load;
        public ulong Total, Available, TotalPage, AvailablePage, TotalVirtual, AvailableVirtual, Extended;
    }

    [DllImport("kernel32.dll", ExactSpelling = true)]
    internal static extern bool GlobalMemoryStatusEx(ref SystemMemory memory);

    internal sealed record Drive(string Path, bool Remote);
    internal static Drive[] GetDrives() =>
        Environment.GetLogicalDrives().Select(path => new Drive(path, GetDriveTypeW(path) == 4)).ToArray();

    internal static string? KnownPath(string id)
    {
        var guid = Guid.Parse(id);
        var hr = SHGetKnownFolderPath(in guid, 0x4000, 0, out var path); // KF_FLAG_DONT_VERIFY
        try { return hr >= 0 ? Marshal.PtrToStringUni(path) : null; }
        finally { Marshal.FreeCoTaskMem(path); }
    }

    internal static BitmapSource? Icon(string path, bool folder, bool useAttributes)
    {
        const uint iconSmall = 0x100 | 1;
        SHGetFileInfoW(path, folder ? 0x10u : 0x80u, out var result,
            (uint)Marshal.SizeOf<FileInfoNative>(), iconSmall | (useAttributes ? 0x10u : 0));
        if (result.Icon == 0) return null;
        try
        {
            var image = Imaging.CreateBitmapSourceFromHIcon(result.Icon, Int32Rect.Empty, BitmapSizeOptions.FromEmptyOptions());
            image.Freeze();
            return image;
        }
        finally { DestroyIcon(result.Icon); }
    }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct FileInfoNative
    {
        public nint Icon;
        public int IconIndex;
        public uint Attributes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string DisplayName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 80)] public string TypeName;
    }

    [DllImport("shell32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern nint SHGetFileInfoW(string path, uint attributes, out FileInfoNative info, uint size, uint flags);
    [DllImport("user32.dll", ExactSpelling = true)]
    private static extern bool DestroyIcon(nint icon);
    [DllImport("kernel32.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern uint GetDriveTypeW(string path);
    [DllImport("shell32.dll", ExactSpelling = true)]
    private static extern int SHGetKnownFolderPath(in Guid id, uint flags, nint token, out nint path);
    [DllImport("user32.dll", ExactSpelling = true)]
    internal static extern uint GetClipboardSequenceNumber();

}

internal sealed class ShellSta : IDisposable
{
    private readonly TaskCompletionSource<System.Windows.Threading.Dispatcher> ready =
        new(TaskCreationOptions.RunContinuationsAsynchronously);

    public ShellSta(string name)
    {
        var thread = new Thread(() =>
        {
            ready.SetResult(System.Windows.Threading.Dispatcher.CurrentDispatcher);
            System.Windows.Threading.Dispatcher.Run();
        }) { Name = name, IsBackground = true };
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
    }

    public async Task<T> RunAsync<T>(Func<T> action, CancellationToken token = default)
    {
        var dispatcher = await ready.Task.ConfigureAwait(false);
        return await dispatcher.InvokeAsync(action, System.Windows.Threading.DispatcherPriority.Normal, token).Task.ConfigureAwait(false);
    }

    public void Dispose() => _ = ready.Task.ContinueWith(task =>
        task.Result.BeginInvokeShutdown(System.Windows.Threading.DispatcherPriority.Send), TaskScheduler.Default);
}
