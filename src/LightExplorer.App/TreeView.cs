using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.App;

public partial class MainWindow
{
    private TreeNode? favoriteRoot;
    private CancellationTokenSource? treeExpand;

    private async Task BuildTreeAsync(ShellNative.Drive[] drives)
    {
        var root = new TreeNode("お気に入り") { Expanded = true, Loaded = true };
        favoriteRoot = root;
        foreach (var path in favorites) root.Children.Add(TreeNode.Folder(TitleFor(path), path));
        Model.Roots.Add(root);
        Model.Roots.Add(TreeNode.Folder("ホーム", Home));
        var pc = new TreeNode("PC") { Expanded = true, Loaded = true };
        foreach (var drive in drives) pc.Children.Add(TreeNode.Folder(drive.Path, drive.Path));
        Model.Roots.Add(pc);
        Model.Roots.Add(new TreeNode("ネットワーク（UNC パスを入力）"));
        var known = await Task.Run(() =>
        {
            (string Name, string Id)[] locations =
            [
                ("デスクトップ", "B4BFCC3A-DB2C-424C-B029-7FE99A87C641"),
                ("ダウンロード", "374DE290-123F-4565-9164-39C4925E467B"),
                ("ドキュメント", "FDD39AD0-238F-46AF-ADB4-6C85480369C7"),
                ("ピクチャ", "33E28130-4E1E-4676-835A-98395C3BC3BB")
            ];
            return locations.Select(k => (k.Name, Path: ShellNative.KnownPath(k.Id))).ToArray();
        });
        if (closing) return;
        var index = 2;
        foreach (var item in known)
            if (TryPath(item.Path, out var path)) Model.Roots.Insert(index++, TreeNode.Folder(item.Name, path));
        if (Model.Active is { } active) SyncTree(active.Path);
    }

    private static string TitleFor(string path) => Path.GetFileName(Path.TrimEndingDirectorySeparator(path))
        is { Length: > 0 } title ? title : path;

    private void AddFavorite(string path)
    {
        if (favorites.Count >= 100 || !favorites.Add(path)) return;
        favoriteRoot?.Children.Add(TreeNode.Folder(TitleFor(path), path));
    }

    private async void TreeExpanded(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is not TreeViewItem { DataContext: TreeNode { Path: { } path, Loaded: false } node }) return;
        treeExpand?.Cancel();
        // Keep the CTS alive until the asynchronous operation observing its token completes.
        using var operation = new CancellationTokenSource();
        treeExpand = operation;
        var token = operation.Token;
        var hidden = Model.ShowHidden;
        try
        {
            var network = IsNetwork(path);
            var rows = await Model.Reader.RunIoAsync(network, () => DirectoryReader.Enumerate(path, hidden)
                .TakeWhile(_ => !token.IsCancellationRequested).Where(row => row.IsFolder).ToArray(), token);
            if (!closing && !token.IsCancellationRequested) FillChildren(node, rows);
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { }
        catch (Exception ex) when (DirectoryReader.IsDirectoryError(ex))
        {
            if (closing || token.IsCancellationRequested) return;
            node.Children.Clear();
            node.Children.Add(new TreeNode(DirectoryReader.Describe(ex)));
        }
        finally { if (treeExpand == operation) treeExpand = null; }
    }

    private static void FillChildren(TreeNode node, FileRow[] rows)
    {
        var previous = node.Children.Where(n => n.Path is not null).ToDictionary(n => n.Path!, StringComparer.Ordinal);
        node.Children.Clear();
        foreach (var row in rows.Where(r => r.IsFolder).Order(new FileRowOrder("Name", false)))
            node.Children.Add(previous.TryGetValue(row.FullPath, out var existing)
                ? existing : TreeNode.Folder(row.Name, row.FullPath));
        node.Loaded = true;
    }

    private async void TreeSelected(object sender, RoutedPropertyChangedEventArgs<object> e)
    {
        if (!syncingTree && e.NewValue is TreeNode { Path: { } path } && Model.Active?.Path != path)
            await NavigateAsync(path);
    }

    private void SyncTree(string path)
    {
        var node = FindNode(Model.Roots, path);
        syncingTree = true;
        try
        {
            if (FolderTree.SelectedItem is TreeNode selected && selected != node) selected.Selected = false;
            if (node is not null) node.Selected = true;
        }
        finally { syncingTree = false; }
    }

    private static TreeNode? FindNode(IEnumerable<TreeNode> nodes, string path)
    {
        foreach (var node in nodes)
        {
            if (node.Path == path) return node;
            if (FindNode(node.Children, path) is { } child) return child;
        }
        return null;
    }

    private void TreeContext(object sender, ContextMenuEventArgs e)
    {
        if (Ancestor<TreeViewItem>(e.OriginalSource as DependencyObject)?.DataContext is not TreeNode { Path: { } path } node)
        { e.Handled = true; return; }
        var menu = FolderTree.ContextMenu;
        menu.Items.Clear();
        AddMenu(menu, "新しいタブで開く", async () => await SwitchAsync(AddNewTab(path)));
        AddMenu(menu, "パスをコピー", () => CopyText(path));
        AddMenu(menu, "お気に入りに追加", () => AddFavorite(path), !favorites.Contains(path));
        if (favoriteRoot?.Children.Contains(node) is true)
        {
            AddMenu(menu, "お気に入りから削除", () => { favorites.Remove(path); favoriteRoot.Children.Remove(node); });
            AddMenu(menu, "お気に入りで前へ", () =>
            {
                var index = favoriteRoot.Children.IndexOf(node);
                favoriteRoot.Children.Move(index, index - 1);
                var paths = favoriteRoot.Children.Select(child => child.Path!).ToArray();
                favorites.Clear();
                foreach (var value in paths) favorites.Add(value);
            }, favoriteRoot.Children.IndexOf(node) > 0);
        }
    }

    private async void IconLoaded(object sender, RoutedEventArgs e) => await SetIconAsync((Image)sender);
    private async void IconDataChanged(object sender, DependencyPropertyChangedEventArgs e)
    {
        var image = (Image)sender;
        image.Tag = null;
        await SetIconAsync(image);
    }
    private async Task SetIconAsync(Image image)
    {
        if (ReferenceEquals(image.Tag, image.DataContext)) return;
        image.Source = null;
        if (!image.IsLoaded || image.DataContext is not { } item) return;
        var path = item is FileRow row ? row.FullPath : (item as TreeNode)?.Path;
        if (path is null) return;
        image.Tag = item;
        var icon = await icons.GetAsync(item, IsNetwork(path), VisualTreeHelper.GetDpi(image).PixelsPerDip);
        if (!closing && ReferenceEquals(image.DataContext, item))
        {
            image.Source = icon;
            if (icon is null) image.Tag = null;
        }
    }
}
