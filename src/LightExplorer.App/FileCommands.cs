using System.Collections.Specialized;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using LightExplorer.Core;
using LightExplorer.Infrastructure;
using Kind = LightExplorer.App.ShellFileOperation.Kind;

namespace LightExplorer.App;

public partial class MainWindow
{
    private const string PreferredEffect = "Preferred DropEffect";
    private const string CutReceipt = "LightExplorer.LocalCut";
    private ShellSta? shellWorker;
    private bool fileOperationRunning;
    private Point fileStart;
    private bool fileDrag;
    private bool internalFileDrag;
    private uint? localCutSequence;
    private string? localCutReceipt;
    internal int LastShellHResult { get; private set; }
    internal int[] LastShellItems { get; private set; } = [];
    internal ShellFileOperation.Outcome LastShellOutcome { get; private set; }
    private string[] SelectedPaths() => Files.SelectedItems.OfType<FileRow>().Select(row => row.FullPath).ToArray();

    private async Task FileKeysAsync(KeyEventArgs e, Key key, bool control)
    {
        if (Model.Active is not { } tab) return;
        if (control && key == Key.A) { e.Handled = true; Files.SelectAll(); }
        else if (control && key is Key.C or Key.X) { e.Handled = true; CopyFiles(SelectedPaths(), key == Key.X); }
        else if (control && key == Key.V) { e.Handled = true; await PasteAsync(tab.Path); }
        else if (key == Key.Delete)
        {
            e.Handled = true;
            await DeleteAsync(SelectedPaths(), Keyboard.Modifiers.HasFlag(ModifierKeys.Shift));
        }
        else if (key == Key.F2) { e.Handled = true; await RenameAsync(SelectedPaths()); }
        else if (key == Key.Enter && Files.SelectedItem is FileRow row) { e.Handled = true; await OpenAsync(row); }
    }

    private void FileRightMouseDown(object sender, MouseButtonEventArgs e)
    {
        if (Ancestor<ListViewItem>(e.OriginalSource as DependencyObject) is { IsSelected: false } item)
        {
            Files.SelectedItems.Clear();
            item.IsSelected = true;
        }
    }

    private void FileContext(object sender, ContextMenuEventArgs e)
    {
        if (Model.Active is not { } tab) { e.Handled = true; return; }
        var menu = Files.ContextMenu;
        menu.Items.Clear();
        var source = e.OriginalSource as DependencyObject;
        var rows = Ancestor<ListViewItem>(source) is not null || e.CursorLeft < 0
            ? Files.SelectedItems.OfType<FileRow>().ToArray() : [];
        var paths = rows.Select(row => row.FullPath).ToArray();
        var ready = !Model.Loading && !fileOperationRunning;
        var target = tab.Path;
        if (rows.Length == 1)
        {
            var row = rows[0];
            AddMenu(menu, "開く", async () => await OpenAsync(row));
            if (row.IsFolder) AddMenu(menu, "新しいタブで開く", async () => await SwitchAsync(AddNewTab(row.FullPath)));
            if (tab.Query.Length > 0) AddMenu(menu, "格納フォルダーを開く", async () => await NavigateAsync(row.Parent));
            AddMenu(menu, "パスをコピー", () => CopyText(row.FullPath));
        }
        if (paths.Length > 0)
        {
            AddMenu(menu, "コピー", () => CopyFiles(paths, false), ready);
            AddMenu(menu, "切り取り（アプリ内）", () => CopyFiles(paths, true), ready);
            AddMenu(menu, "名前の変更…", async () => await RenameAsync(paths), ready && paths.Length == 1);
            AddMenu(menu, "削除…", async () => await DeleteAsync(paths), ready);
        }
        AddMenu(menu, "貼り付け", async () => await PasteAsync(target), ready);
        AddMenu(menu, "新規フォルダー…", async () =>
        {
            if (AskText("新規フォルダー", "新しいフォルダー") is { } name)
                await OperateAsync(Kind.NewFolder, [], target, name);
        }, ready);
        if (allowDiagnosticShell)
        {
            var folder = rows.Length > 0 ? rows[0].Parent : target;
            AddMenu(menu, "従来形式の Shell メニュー（検証用）", async () => await ShowNativeMenuAsync(folder, paths),
                ready && rows.All(row => row.Parent == folder));
        }
    }

    private async Task ShowNativeMenuAsync(string folder, string[] selection)
    {
        if (!await Task.Run(() => FixtureLocation.IsFixture(folder) && selection.All(FixtureLocation.IsFixture)))
        { Model.Status = "Shell メニューは専用の検証フォルダーで利用できます"; return; }
        if (closing || PresentationSource.FromVisual(this) is not HwndSource owner) return;
        var screen = PointToScreen(Mouse.GetPosition(this));
        try { ShellMenu.Show(owner, folder, selection, (int)screen.X, (int)screen.Y); }
        catch (Exception ex) when (ex is COMException or System.ComponentModel.Win32Exception or NotSupportedException or InvalidCastException)
        { Model.Status = $"Shell メニューを開けません (0x{ex.HResult:X8})"; }
    }

    private void CopyText(string value)
    {
        try { Clipboard.SetText(value); }
        catch (ExternalException) { Model.Status = "クリップボードを利用できません"; }
    }

    private static DataObject FilePayload(string[] paths, DragDropEffects effect)
    {
        var fileList = new StringCollection();
        fileList.AddRange(paths);
        var data = new DataObject();
        data.SetFileDropList(fileList);
        data.SetData(PreferredEffect, new MemoryStream(BitConverter.GetBytes((int)effect), writable: false));
        return data;
    }

    private void CopyFiles(string[] paths, bool cut)
    {
        if (paths.Length == 0 || Model.Loading) return;
        try
        {
            // External recipients see a copy. In-process paste owns the move and its completion.
            var payload = FilePayload(paths, DragDropEffects.Copy);
            var receipt = cut ? Guid.NewGuid().ToString("N") : null;
            if (receipt is not null) payload.SetData(CutReceipt, receipt);
            Clipboard.SetDataObject(payload, true);
            localCutSequence = cut ? ShellNative.GetClipboardSequenceNumber() : null;
            localCutReceipt = receipt;
            Model.Status = $"{paths.Length:N0} 件を{(cut ? "アプリ内で切り取り" : "コピー")}しました";
        }
        catch (ExternalException) { Model.Status = "クリップボードを利用できません"; }
    }

    private static string[] DropPaths(IDataObject? data) =>
        data?.GetData(DataFormats.FileDrop, false) is string[] paths && paths.Length > 0 &&
        paths.All(path => TryPath(path, out var full) && string.Equals(path, full, StringComparison.Ordinal))
            ? paths : [];

    private async Task PasteAsync(string destination)
    {
        try
        {
            var before = ShellNative.GetClipboardSequenceNumber();
            var data = Clipboard.GetDataObject();
            var paths = DropPaths(data);
            if (paths.Length == 0) return;
            var effect = DragDropEffects.Copy;
            if (data!.GetData(PreferredEffect, false) is MemoryStream stream && stream.Length >= sizeof(int))
                effect = (DragDropEffects)BitConverter.ToInt32(stream.ToArray());
            if (before != ShellNative.GetClipboardSequenceNumber()) return;
            var move = before != 0 && localCutSequence == before && localCutReceipt is { } receipt &&
                string.Equals(data.GetData(CutReceipt, false) as string, receipt, StringComparison.Ordinal);
            if (!move && effect != DragDropEffects.Copy)
            {
                Model.Status = "外部からの切り取りはコピーでやり直してください";
                return;
            }
            var completed = await OperateAsync(move ? Kind.Move : Kind.Copy, paths, destination);
            if (move)
            {
                localCutSequence = null;
                localCutReceipt = null;
                if (completed && before == ShellNative.GetClipboardSequenceNumber()) Clipboard.Clear();
            }
        }
        catch (ExternalException) { Model.Status = "クリップボードを利用できません"; }
    }

    private async Task DeleteAsync(string[] paths, bool permanent = false)
    {
        if (paths.Length == 0 || Model.Loading || fileOperationRunning) return;
        var message = permanent ? $"{paths.Length:N0} 件を完全に削除します。続けますか？" :
            $"{paths.Length:N0} 件をごみ箱へ移動します。場所や設定によっては完全に削除されます。続けますか？";
        if (MessageBox.Show(this, message,
            "削除の確認", MessageBoxButton.YesNo, MessageBoxImage.Warning, MessageBoxResult.No) == MessageBoxResult.Yes)
            await OperateAsync(permanent ? Kind.PermanentDelete : Kind.Delete, paths, "");
    }

    private async Task RenameAsync(string[] paths)
    {
        if (paths.Length != 1 || Model.Loading || fileOperationRunning) return;
        if (AskText("名前の変更", Path.GetFileName(paths[0])) is { } name && name != Path.GetFileName(paths[0]))
            await OperateAsync(Kind.Rename, paths, "", name);
    }

    internal async Task<bool> OperateAsync(Kind kind, string[] paths, string destination, string? name = null)
    {
        if (explorer is not null)
        {
            Model.Status = "ExplorerBrowser 検証モードではアプリ側のファイル変更を停止しています";
            return false;
        }
        if (fileOperationRunning || Model.Loading || closing) return false;
        fileOperationRunning = true;
        LastShellHResult = 0;
        LastShellItems = [];
        LastShellOutcome = ShellFileOperation.Outcome.Unknown;
        shellWorker ??= new ShellSta("Shell file operations");
        var hwnd = Handle;
        Model.Status = "ファイル操作中…";
        try
        {
            var result = await shellWorker.RunAsync(() => ShellFileOperation.Execute(kind, paths, destination, name, hwnd));
            LastShellHResult = result.FinishCode;
            LastShellItems = result.Items.Select(item => item.Code).ToArray();
            LastShellOutcome = result.Status;
            Model.Status = result.Text;
            return result.Succeeded;
        }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex) || ex is COMException or InvalidCastException)
        {
            LastShellHResult = ex.HResult;
            LastShellOutcome = ShellFileOperation.Outcome.Failed;
            Model.Status = $"ファイル操作を実行できません (0x{ex.HResult:X8})";
            return false;
        }
        finally
        {
            fileOperationRunning = false;
        }
    }

    private void FileMouseDown(object sender, MouseButtonEventArgs e)
    {
        fileStart = e.GetPosition(Files);
        fileDrag = Ancestor<ListViewItem>(e.OriginalSource as DependencyObject) is not null && !Model.Loading;
    }

    private void FileMouseMove(object sender, MouseEventArgs e)
    {
        if (!fileDrag || e.LeftButton != MouseButtonState.Pressed || !BeyondDrag(fileStart, e.GetPosition(Files))) return;
        fileDrag = false;
        var paths = SelectedPaths();
        if (paths.Length == 0) return;
        // The receiving application owns the transfer. There is no second deletion at the source.
        internalFileDrag = true;
        try { DragDrop.DoDragDrop(Files, FilePayload(paths, DragDropEffects.Copy), DragDropEffects.Copy); }
        finally { internalFileDrag = false; }
    }

    private string? DropDestination(object sender, object source)
    {
        var element = source as DependencyObject;
        if (sender == Tabs) return (Ancestor<ListBoxItem>(element)?.DataContext as TabState)?.Path;
        if (sender == FolderTree) return (Ancestor<TreeViewItem>(element)?.DataContext as TreeNode)?.Path;
        return Ancestor<ListViewItem>(element)?.DataContext is FileRow { IsFolder: true } row
            ? row.FullPath : Model.Active?.Path;
    }

    private DragDropEffects DropEffect(DragEventArgs e, string destination, string[] paths)
    {
        if (paths.Length == 0 || e.KeyStates.HasFlag(DragDropKeyStates.AltKey) ||
            e.KeyStates.HasFlag(DragDropKeyStates.ControlKey) && e.KeyStates.HasFlag(DragDropKeyStates.ShiftKey))
            return DragDropEffects.None;
        if (!internalFileDrag)
            return !e.KeyStates.HasFlag(DragDropKeyStates.ShiftKey) && e.AllowedEffects.HasFlag(DragDropEffects.Copy)
                ? DragDropEffects.Copy : DragDropEffects.None;
        var effect = e.KeyStates.HasFlag(DragDropKeyStates.ControlKey) ? DragDropEffects.Copy :
            e.KeyStates.HasFlag(DragDropKeyStates.ShiftKey) ||
            paths.All(path => string.Equals(Path.GetPathRoot(path), Path.GetPathRoot(destination), StringComparison.OrdinalIgnoreCase))
                ? DragDropEffects.Move : DragDropEffects.Copy;
        return effect;
    }

    private void DragOverFilesOrTab(object sender, DragEventArgs e)
    {
        e.Effects = sender == Tabs && tabInDrag is not null && e.Data.GetDataPresent(TabDrag, false)
            ? DragDropEffects.Move : DragDropEffects.None;
        if (e.Effects == DragDropEffects.None && !Model.Loading && !fileOperationRunning &&
            DropDestination(sender, e.OriginalSource) is { } destination)
            e.Effects = DropEffect(e, destination, DropPaths(e.Data));
        // The external OLE contract advertises COPY only, even for an internal move.
        if (internalFileDrag && e.Effects == DragDropEffects.Move && tabInDrag is null)
            e.Effects = DragDropEffects.Copy;
        e.Handled = true;
    }

    private async void DropOnTabs(object sender, DragEventArgs e)
    {
        if (tabInDrag is { } tab && e.Data.GetDataPresent(TabDrag, false))
        {
            if (Ancestor<ListBoxItem>(e.OriginalSource as DependencyObject) is { DataContext: TabState target } item)
                Reorder(tab, target, e.GetPosition(item).X > item.ActualWidth / 2);
            e.Handled = true;
        }
        else await DropFilesAsync(sender, e);
    }

    private async void DropOnTree(object sender, DragEventArgs e) => await DropFilesAsync(sender, e);
    private async void DropOnFiles(object sender, DragEventArgs e) => await DropFilesAsync(sender, e);

    private async Task DropFilesAsync(object sender, DragEventArgs e)
    {
        e.Handled = true;
        e.Effects = DragDropEffects.None;
        if (Model.Loading || fileOperationRunning || DropDestination(sender, e.OriginalSource) is not { } destination) return;
        var paths = DropPaths(e.Data);
        var effect = DropEffect(e, destination, paths);
        if (effect == DragDropEffects.None) return;
        // Do not report MOVE completion to OLE before our asynchronous Shell operation has finished.
        // The destination performs the move itself and returns None to avoid any source-side deletion.
        await OperateAsync(effect == DragDropEffects.Move ? Kind.Move : Kind.Copy, paths, destination);
    }
}
