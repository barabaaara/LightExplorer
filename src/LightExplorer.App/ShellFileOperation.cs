using System.IO;
using System.Runtime.InteropServices;
using static LightExplorer.App.ShellNative;

namespace LightExplorer.App;

internal static class ShellFileOperation
{
    public enum Kind { Copy, Move, Rename, Delete, PermanentDelete, NewFolder }
    public enum ItemState { Completed, Skipped, Failed, Unknown }
    public enum Outcome { Completed, Partial, Failed, Cancelled, Unknown, Skipped }
    public sealed record ItemResult(int Code, ItemState State, string? Source);
    public sealed record Result(bool Aborted, int FinishCode, ItemResult[] Items, int Expected, int ConfirmedRoots)
    {
        public Outcome Status => Aborted || IsCancellation(FinishCode) || Items.Any(item => IsCancellation(item.Code)) ? Outcome.Cancelled :
            FinishCode == 0 && ConfirmedRoots == Expected && Items.All(item => item.State == ItemState.Completed) ? Outcome.Completed :
            ConfirmedRoots > 0 ? Outcome.Partial :
            FinishCode < 0 || Items.Any(item => item.State == ItemState.Failed) ? Outcome.Failed :
            FinishCode == 0 && Expected > 0 && Items.Length == Expected &&
                Items.All(item => item.State == ItemState.Skipped) ? Outcome.Skipped : Outcome.Unknown;
        public bool Succeeded => Status == Outcome.Completed;
        public string Text => (Status switch
        {
            Outcome.Completed => "ファイル操作が完了しました",
            Outcome.Cancelled => "ファイル操作を中止しました",
            Outcome.Skipped => "すべての対象をスキップしました",
            Outcome.Partial => "ファイル操作の一部が未完了です",
            Outcome.Failed => "ファイル操作に失敗しました",
            _ => "ファイル操作の結果を確定できません"
        }) + $" · 対象の完了 {ConfirmedRoots:N0}/{Expected:N0}" +
            $" · スキップ {Items.Count(item => item.State == ItemState.Skipped):N0}" +
            $" · 0x{(FinishCode != 0 ? FinishCode : Items.FirstOrDefault(item => item.State != ItemState.Completed)?.Code ?? 0):X8}";

        private static bool IsCancellation(int code) => code is
            unchecked((int)0x800704C7) or // HRESULT_FROM_WIN32(ERROR_CANCELLED)
            unchecked((int)0x80270000) or // COPYENGINE_E_USER_CANCELLED
            unchecked((int)0x80270001);   // COPYENGINE_E_CANCELLED
    }

    public static Result Execute(Kind kind, string[] paths, string destination, string? name, nint hwnd
#if SHELL_PROBE
        , uint? diagnosticFlags = null, bool omitSink = false, bool explicitProgress = false,
        int cancelBeforeCopyNumber = 0
#endif
        )
    {
        var deleting = kind is Kind.Delete or Kind.PermanentDelete;
        var validateTarget = kind is Kind.Copy or Kind.Move or Kind.NewFolder;
        if (validateTarget && !File.GetAttributes(destination).HasFlag(FileAttributes.Directory))
            throw new IOException("Destination is not a folder.");
        if (kind is Kind.Rename or Kind.NewFolder && !ValidName(name))
            throw new ArgumentException("Invalid name.");

        var sources = paths.Distinct(StringComparer.Ordinal).ToArray();
        if (sources.Length == 0 && kind != Kind.NewFolder) throw new ArgumentException("No source items.");
        if (kind == Kind.Rename && sources.Length != 1) throw new ArgumentException("Rename requires one item.");
        foreach (var source in sources)
        {
            var attributes = File.GetAttributes(source);
            if (Path.GetPathRoot(source) == source) throw new IOException("Drive roots cannot be operated on.");
            if (validateTarget && string.Equals(Path.GetDirectoryName(source), destination, StringComparison.OrdinalIgnoreCase) &&
                kind is Kind.Move) throw new IOException("The item is already in the destination.");
            if (validateTarget && attributes.HasFlag(FileAttributes.Directory) &&
                (SameOrChild(destination, source) || HasLinkAncestor(source) || HasLinkAncestor(destination)))
                throw new IOException("Destination overlaps the source or traverses a reparse point.");
            if ((deleting || kind == Kind.Move) && HasLinkAncestor(source))
                throw new IOException("Destructive operations on reparse points are disabled in the PoC.");
        }
        if (sources.Any(source => (deleting || kind == Kind.Move) &&
            sources.Any(other => !string.Equals(source, other, StringComparison.OrdinalIgnoreCase) && SameOrChild(source, other))))
            throw new IOException("An ancestor and its descendant are selected.");

        var component = Type.GetTypeFromCLSID(new Guid("3AD05575-8857-4850-9277-11B85BDB8E09"), true)!;
        var operation = (IFileOperation)Activator.CreateInstance(component)!;
#if SHELL_PROBE
        IOperationsProgressDialog? progress = null;
#endif
        IShellItem? target = null;
        var acquired = new List<IShellItem>();
        var canonicalSources = new HashSet<string>(StringComparer.Ordinal);
        var sink = new ProgressSink();
#if SHELL_PROBE
        sink.CancelBeforeCopyNumber = cancelBeforeCopyNumber;
#endif
        uint? cookie = null;
        try
        {
            Check(operation.SetOwnerWindow(hwnd));
            // Keep the Shell progress and confirmation UI. The location line retained a
            // GDI object per transfer on the Windows build covered by the final PoC.
            const uint dontDisplayLocations = 0x80000000u; // FOFX_DONTDISPLAYLOCATIONS
            var flags = kind switch
            {
                Kind.Delete => 0x00084040u, // FOF_ALLOWUNDO | FOF_WANTNUKEWARNING | FOFX_RECYCLEONDELETE
                Kind.Rename => 0x00000004u, // FOF_SILENT (progress only)
                Kind.Copy or Kind.Move => dontDisplayLocations,
                _ => 0u
            };
#if SHELL_PROBE
            if (diagnosticFlags is { } overrideFlags && kind is Kind.Copy or Kind.Move)
                flags = overrideFlags;
            if (explicitProgress)
            {
                var dialog = Type.GetTypeFromCLSID(new Guid("F8383852-FCD3-11d1-A6B9-006097DF5BD4"), true)!;
                progress = (IOperationsProgressDialog)Activator.CreateInstance(dialog)!;
                var pointer = Marshal.GetComInterfaceForObject<IOperationsProgressDialog, IOperationsProgressDialog>(progress);
                try { Check(operation.SetProgressDialog(pointer)); }
                finally { Marshal.Release(pointer); }
            }
#endif
            Check(operation.SetOperationFlags(flags));
#if SHELL_PROBE
            if (!omitSink)
#endif
            {
                Check(operation.Advise(sink, out var subscription));
                cookie = subscription;
            }
            if (validateTarget) target = Item(destination);
            foreach (var path in sources)
            {
                var item = Item(path);
                acquired.Add(item);
                var native = Marshal.GetComInterfaceForObject<IShellItem, IShellItem>(item);
                try
                {
                    var canonical = SourcePath(native);
                    if (canonical is null || !canonicalSources.Add(canonical))
                        throw new IOException("Shell could not identify distinct file-system sources.");
                }
                finally { Marshal.Release(native); }
                Check(kind switch
                {
                    Kind.Copy => operation.CopyItem(item, target!, null, null),
                    Kind.Move => operation.MoveItem(item, target!, null, null),
                    Kind.Rename => operation.RenameItem(item, name!, null),
                    Kind.Delete or Kind.PermanentDelete => operation.DeleteItem(item, null),
                    _ => throw new InvalidOperationException()
                });
            }
            if (kind == Kind.NewFolder) Check(operation.NewItem(target!, 0x10, name!, null, null));
            var execution = operation.PerformOperations();
            var abortResult = operation.GetAnyOperationsAborted(out var aborted);
            var finish = execution != 0 ? execution : abortResult != 0 ? abortResult : sink.Finish;
#if SHELL_PROBE
            if (omitSink) finish = execution != 0 ? execution : abortResult;
#endif
            var completed = sink.Results.Where(item => item.State == ItemState.Completed).ToArray();
            var confirmedRoots = kind == Kind.NewFolder ? (completed.Length == 1 ? 1 : 0) :
                canonicalSources.Intersect(completed.Select(item => item.Source), StringComparer.Ordinal).Count();
            return new Result(abortResult == 0 && aborted, finish, [.. sink.Results],
                kind == Kind.NewFolder ? 1 : sources.Length, confirmedRoots);
        }
        finally
        {
            if (cookie is { } id) operation.Unadvise(id);
            foreach (var item in acquired) Release(item);
            Release(target);
            Release(operation);
#if SHELL_PROBE
            if (progress is not null)
            {
                progress.StopProgressDialog();
                Release(progress);
            }
#endif
        }
    }

#if SHELL_PROBE
    [ComImport, Guid("0C9FB851-E5C9-43EB-A370-F0677B13874C"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IOperationsProgressDialog
    {
        [PreserveSig] int StartProgressDialog(nint owner, uint flags);
        [PreserveSig] int StopProgressDialog();
    }
#endif

    private static bool SameOrChild(string path, string ancestor) =>
        path.Equals(ancestor, StringComparison.OrdinalIgnoreCase) ||
        path.StartsWith(Path.TrimEndingDirectorySeparator(ancestor) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);

    private static bool HasLinkAncestor(string path)
    {
        for (string? current = path; current is not null; current = Path.GetDirectoryName(current))
            if ((File.GetAttributes(current) & FileAttributes.ReparsePoint) != 0) return true;
        return false;
    }

    internal static bool ValidName(string? name)
    {
        if (string.IsNullOrWhiteSpace(name) || name is "." or ".." || name.EndsWith('.') || name.EndsWith(' ') ||
            name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) return false;
        var stem = name.Split('.')[0].TrimEnd().ToUpperInvariant();
        return stem is not ("CON" or "PRN" or "AUX" or "NUL" or "CONIN$" or "CONOUT$") &&
            !(stem.Length == 4 && (stem.StartsWith("COM", StringComparison.Ordinal) || stem.StartsWith("LPT", StringComparison.Ordinal)) &&
              "123456789¹²³".Contains(stem[3]));
    }

    [ComImport, Guid("947AAB5F-0A5C-4C13-B4D6-4BF7836FC9F8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IFileOperation
    {
        [PreserveSig] int Advise(IProgressSink sink, out uint cookie);
        [PreserveSig] int Unadvise(uint cookie);
        [PreserveSig] int SetOperationFlags(uint flags);
        [PreserveSig] int SetProgressMessage([MarshalAs(UnmanagedType.LPWStr)] string message);
        [PreserveSig] int SetProgressDialog(nint dialog);
        [PreserveSig] int SetProperties(nint properties);
        [PreserveSig] int SetOwnerWindow(nint hwnd);
        [PreserveSig] int ApplyPropertiesToItem(IShellItem item);
        [PreserveSig] int ApplyPropertiesToItems(nint items);
        [PreserveSig] int RenameItem(IShellItem item, [MarshalAs(UnmanagedType.LPWStr)] string name, IProgressSink? sink);
        [PreserveSig] int RenameItems(nint items, [MarshalAs(UnmanagedType.LPWStr)] string name);
        [PreserveSig] int MoveItem(IShellItem item, IShellItem destination, [MarshalAs(UnmanagedType.LPWStr)] string? name, IProgressSink? sink);
        [PreserveSig] int MoveItems(nint items, IShellItem destination);
        [PreserveSig] int CopyItem(IShellItem item, IShellItem destination, [MarshalAs(UnmanagedType.LPWStr)] string? name, IProgressSink? sink);
        [PreserveSig] int CopyItems(nint items, IShellItem destination);
        [PreserveSig] int DeleteItem(IShellItem item, IProgressSink? sink);
        [PreserveSig] int DeleteItems(nint items);
        [PreserveSig] int NewItem(IShellItem destination, uint attributes, [MarshalAs(UnmanagedType.LPWStr)] string name,
            [MarshalAs(UnmanagedType.LPWStr)] string? template, IProgressSink? sink);
        [PreserveSig] int PerformOperations();
        [PreserveSig] int GetAnyOperationsAborted([MarshalAs(UnmanagedType.Bool)] out bool aborted);
    }

    [ComImport, Guid("04B0F1A7-9490-44BC-96E1-4296A31252E2"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IProgressSink
    {
        [PreserveSig] int StartOperations();
        [PreserveSig] int FinishOperations(int result);
        [PreserveSig] int PreRenameItem(uint flags, nint item, nint name);
        [PreserveSig] int PostRenameItem(uint flags, nint item, nint name, int result, nint created);
        [PreserveSig] int PreMoveItem(uint flags, nint item, nint destination, nint name);
        [PreserveSig] int PostMoveItem(uint flags, nint item, nint destination, nint name, int result, nint created);
        [PreserveSig] int PreCopyItem(uint flags, nint item, nint destination, nint name);
        [PreserveSig] int PostCopyItem(uint flags, nint item, nint destination, nint name, int result, nint created);
        [PreserveSig] int PreDeleteItem(uint flags, nint item);
        [PreserveSig] int PostDeleteItem(uint flags, nint item, int result, nint created);
        [PreserveSig] int PreNewItem(uint flags, nint destination, nint name);
        [PreserveSig] int PostNewItem(uint flags, nint destination, nint name, nint template, uint attributes, int result, nint created);
        [PreserveSig] int UpdateProgress(uint total, uint completed);
        [PreserveSig] int ResetTimer();
        [PreserveSig] int PauseTimer();
        [PreserveSig] int ResumeTimer();
    }

    [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
    private sealed class ProgressSink : IProgressSink
    {
        public int Finish { get; private set; } = unchecked((int)0x80004005);
        public List<ItemResult> Results { get; } = [];
        private readonly Dictionary<nint, string?> before = [];
        private int Capture(nint item)
        {
            if (item != 0) before[item] = SourcePath(item);
            return 0;
        }
        private int Record(nint source, int result, bool atomicMove = false)
        {
            const int childrenAlreadyHandled = 0x00270008; // COPYENGINE_S_DONT_PROCESS_CHILDREN
            var state = result switch
            {
                0 => ItemState.Completed,
                childrenAlreadyHandled when atomicMove => ItemState.Completed,
                0x00270005 => ItemState.Skipped, // COPYENGINE_S_USER_IGNORED
                < 0 => ItemState.Failed,
                _ => ItemState.Unknown
            };
            var path = source == 0 ? null : before.Remove(source, out var original) ? original : SourcePath(source);
            Results.Add(new ItemResult(result, state, path));
            return 0;
        }

        public int StartOperations() => 0;
        public int FinishOperations(int result) { Finish = result; return 0; }
        public int PreRenameItem(uint flags, nint item, nint name) => Capture(item);
        public int PostRenameItem(uint flags, nint item, nint name, int result, nint created) => Record(item, result, created != 0);
        public int PreMoveItem(uint flags, nint item, nint destination, nint name) => Capture(item);
        public int PostMoveItem(uint flags, nint item, nint destination, nint name, int result, nint created) => Record(item, result, created != 0);
        public int PreCopyItem(uint flags, nint item, nint destination, nint name)
        {
#if SHELL_PROBE
            if (CancelBeforeCopyNumber != 0 && ++diagnosticCopyRequests == CancelBeforeCopyNumber)
                return unchecked((int)0x800704C7); // HRESULT_FROM_WIN32(ERROR_CANCELLED)
#endif
            return Capture(item);
        }
#if SHELL_PROBE
        private int diagnosticCopyRequests;
        public int CancelBeforeCopyNumber { get; set; }
#endif
        public int PostCopyItem(uint flags, nint item, nint destination, nint name, int result, nint created) => Record(item, result);
        public int PreDeleteItem(uint flags, nint item) => Capture(item);
        public int PostDeleteItem(uint flags, nint item, int result, nint created) => Record(item, result);
        public int PreNewItem(uint flags, nint destination, nint name) => 0;
        public int PostNewItem(uint flags, nint destination, nint name, nint template, uint attributes, int result, nint created) => Record(0, result);
        public int UpdateProgress(uint total, uint completed) => 0;
        public int ResetTimer() => 0;
        public int PauseTimer() => 0;
        public int ResumeTimer() => 0;
    }

    [UnmanagedFunctionPointer(CallingConvention.StdCall)]
    private delegate int GetDisplayName(nint item, uint format, out nint name);

    private static string? SourcePath(nint item)
    {
        // Callback IShellItem is borrowed. Call its GetDisplayName slot without creating
        // or releasing an RCW, and free only the returned CoTaskMem string.
        var slot = Marshal.ReadIntPtr(Marshal.ReadIntPtr(item), 5 * IntPtr.Size);
        var getName = Marshal.GetDelegateForFunctionPointer<GetDisplayName>(slot);
        var status = getName(item, 0x80058000, out var name); // SIGDN_FILESYSPATH
        try { return status == 0 ? Marshal.PtrToStringUni(name) : null; }
        finally { Marshal.FreeCoTaskMem(name); }
    }
}
