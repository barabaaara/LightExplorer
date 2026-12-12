using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.App;

public partial class MainWindow
{
    private Point tabStart;
    private TabState? draggedTab;
    private const string TabDrag = "LightExplorer.Tab";

    private async void TabSelected(object sender, SelectionChangedEventArgs e)
    {
        if (!switching && ReferenceEquals(e.Source, Tabs) && Tabs.SelectedItem is TabState tab) await SwitchAsync(tab);
    }

    private async void AddTabClick(object sender, RoutedEventArgs e) => await SwitchAsync(AddNewTab(Model.Active?.Path ?? Home));

    private async void CloseTabClick(object sender, RoutedEventArgs e)
    {
        e.Handled = true;
        if (((FrameworkElement)sender).DataContext is TabState tab) await CloseAsync(tab);
    }

    private async void TabMiddleClick(object sender, MouseButtonEventArgs e)
    {
        if (e.ChangedButton != MouseButton.Middle ||
            Ancestor<ListBoxItem>(e.OriginalSource as DependencyObject)?.DataContext is not TabState tab) return;
        e.Handled = true;
        await CloseAsync(tab);
    }

    private void TabMouseDown(object sender, MouseButtonEventArgs e)
    {
        var source = e.OriginalSource as DependencyObject;
        draggedTab = Ancestor<ButtonBase>(source) is null ? Ancestor<ListBoxItem>(source)?.DataContext as TabState : null;
        tabStart = e.GetPosition(Tabs);
    }

    private void TabMouseMove(object sender, MouseEventArgs e)
    {
        if (e.LeftButton != MouseButtonState.Pressed || draggedTab is not { } tab || !BeyondDrag(tabStart, e.GetPosition(Tabs)))
            return;
        draggedTab = null;
        // Only this window accepts the opaque token; it is not a file drop payload.
        tabInDrag = tab;
        try { DragDrop.DoDragDrop(Tabs, new DataObject(TabDrag, "tab"), DragDropEffects.Move); }
        finally { tabInDrag = null; }
    }

    private TabState? tabInDrag;
    internal void Reorder(TabState source, TabState target, bool after)
    {
        var old = Model.Tabs.IndexOf(source);
        var next = Model.Tabs.IndexOf(target);
        if (old < 0 || next < 0 || old == next) return;
        var insertion = next + (after ? 1 : 0);
        if (old < insertion) insertion--;
        if (insertion != old) Model.Tabs.Move(old, insertion);
    }

    private void TabContext(object sender, ContextMenuEventArgs e)
    {
        var tab = Ancestor<ListBoxItem>(e.OriginalSource as DependencyObject)?.DataContext as TabState ?? Model.Active;
        if (tab is null) { e.Handled = true; return; }
        var menu = Tabs.ContextMenu;
        menu.Items.Clear();
        AddMenu(menu, tab.Pinned ? "固定を解除" : "タブを固定", () => tab.Pinned = !tab.Pinned);
        AddMenu(menu, "グループを設定…", () =>
        {
            if (AskText("グループ名（空欄で解除）", tab.Group) is { } value) tab.Group = value.Trim();
        });
        if (tab.Group.Length > 0)
        {
            AddMenu(menu, "グループ名を変更…", () =>
            {
                if (AskText("新しいグループ名", tab.Group) is not { Length: > 0 } value) return;
                var old = tab.Group;
                foreach (var member in Model.Tabs.Where(t => t.Group == old)) member.Group = value.Trim();
            });
        }
        AddMenu(menu, "タブの色…", () => ChooseColor([tab]));
        if (tab.Group.Length > 0)
            AddMenu(menu, "グループの色…", () => ChooseColor(Model.Tabs.Where(t => t.Group == tab.Group).ToArray()));
    }

    private void ChooseColor(TabState[] tabs)
    {
        if (AskText("識別色（#RRGGBB、空欄で解除）", "") is not { } value) return;
        var color = value.Length == 0 ? "#00000000" : value.Length == 7 && value[0] == '#'
            ? ValidColor("#FF" + value[1..]) : "#00000000";
        if (value.Length > 0 && color == "#00000000") { Model.Status = "色は #RRGGBB で入力してください"; return; }
        foreach (var tab in tabs) tab.Color = color;
    }

    private void BuildBreadcrumb(string path)
    {
        Address.Visibility = Visibility.Collapsed;
        AddressDisplay.Visibility = Visibility.Visible;
        if (explorer is not null)
        {
            Breadcrumb.Children.Clear();
            var label = new TextBlock
            {
                Text = path == ExplorerInterop.ComputerLocation ? "PC" :
                    Model.Active?.Path == path ? Model.Active.ShellDisplayName ?? path : path,
                Margin = new Thickness(6), TextTrimming = TextTrimming.CharacterEllipsis
            };
            Breadcrumb.Children.Add(label);
            return;
        }
        var root = Path.GetPathRoot(path)!;
        var current = root;
        var index = 0;
        AddCrumb(root, current);
        foreach (var part in path[root.Length..].Split(Path.DirectorySeparatorChar, StringSplitOptions.RemoveEmptyEntries))
        {
            current = Path.Combine(current, part);
            AddCrumb("›  " + part, current);
        }
        if (Breadcrumb.Children.Count > index)
            Breadcrumb.Children.RemoveRange(index, Breadcrumb.Children.Count - index);
        Dispatcher.BeginInvoke(() => Ancestor<ScrollViewer>(Breadcrumb)?.ScrollToRightEnd());

        void AddCrumb(string label, string destination)
        {
            Button button;
            if (index < Breadcrumb.Children.Count)
                button = (Button)Breadcrumb.Children[index];
            else
            {
                button = new Button { BorderThickness = new Thickness(0), Background = Brushes.Transparent, MinWidth = 30 };
                button.Click += async (sender, _) => await NavigateAsync((string)((Button)sender).Tag);
                Breadcrumb.Children.Add(button);
            }
            index++;
            if (Equals(button.Tag, destination)) return;
            button.Content = label;
            button.ToolTip = destination;
            button.Tag = destination;
        }
    }

    private void EditAddress()
    {
        Model.Address = Model.Active?.Path ?? "";
        AddressDisplay.Visibility = Visibility.Collapsed;
        Address.Visibility = Visibility.Visible;
        Address.Focus();
        Address.SelectAll();
    }

    private void EditAddressClick(object sender, RoutedEventArgs e) => EditAddress();

    private void AddressBlur(object sender, KeyboardFocusChangedEventArgs e)
    {
        Address.Visibility = Visibility.Collapsed;
        AddressDisplay.Visibility = Visibility.Visible;
    }

    private async void AddressKey(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter) { e.Handled = true; await NavigateAsync(Model.Address); }
        if (e.Key == Key.Escape) { e.Handled = true; Files.Focus(); }
    }

    private async void SearchKey(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter) { e.Handled = true; await SearchAsync(Model.Query); }
    }

    private async void SearchClick(object sender, RoutedEventArgs e) => await SearchAsync(Model.Query);
    private void CancelClick(object sender, RoutedEventArgs e) => CancelReading();
    private async void RefreshClick(object sender, RoutedEventArgs e) => await ReloadAsync();
    private async void BackClick(object sender, RoutedEventArgs e) => await TravelAsync(-1);
    private async void ForwardClick(object sender, RoutedEventArgs e) => await TravelAsync(1);
    internal Task TravelAsync(int direction)
    {
        var tab = Model.Active;
        if (explorer?.FullNavigation == true && tab?.PeekTravel(direction) is { } location)
            return LoadAsync(move: new ExplorerMove(location, "history", direction), origin: "history");
        return tab?.Travel(direction) is true ? LoadAsync(origin: "history") : Task.CompletedTask;
    }
    private async void SortClick(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is GridViewColumnHeader { Tag: string column }) await SortAsync(column);
    }

    private void FileSelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        var selection = Files.SelectedItems.OfType<FileRow>();
        Model.SelectionInfo = Files.SelectedItems.Count == 0 ? "" :
            $"{Files.SelectedItems.Count:N0} 項目を選択 · {selection.Sum(row => row.IsFolder ? 0m : row.Size):N0} B";
    }

    private async void ListDoubleClick(object sender, MouseButtonEventArgs e)
    {
        if (Ancestor<ListViewItem>(e.OriginalSource as DependencyObject)?.DataContext is FileRow row) await OpenAsync(row);
    }

    private async Task OpenAsync(FileRow row)
    {
        if (row.IsFolder) { await NavigateAsync(row.FullPath); return; }
        try
        {
            using var process = await Task.Run(() => Process.Start(new ProcessStartInfo(row.FullPath) { UseShellExecute = true }));
        }
        catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException)
        { Model.Status = $"ファイルを開けません (0x{ex.HResult:X8})"; }
    }

    private async void WindowKeys(object sender, KeyEventArgs e)
    {
        var key = e.Key == Key.System ? e.SystemKey : e.Key;
        var modifiers = Keyboard.Modifiers;
        var control = (modifiers & ModifierKeys.Control) != 0;
        var alt = (modifiers & ModifierKeys.Alt) != 0;
        if (control && key == Key.T) { e.Handled = true; await SwitchAsync(AddNewTab(Model.Active?.Path ?? Home)); }
        else if (control && key == Key.W && Model.Active is { } tab) { e.Handled = true; await CloseAsync(tab); }
        else if (control && key == Key.Tab && Model.Active is { } current)
        {
            e.Handled = true;
            var count = Model.Tabs.Count;
            var step = modifiers.HasFlag(ModifierKeys.Shift) ? -1 : 1;
            await SwitchAsync(Model.Tabs[(Model.Tabs.IndexOf(current) + step + count) % count]);
        }
        else if (control && key == Key.L || alt && key == Key.D) { e.Handled = true; EditAddress(); }
        else if (alt && key is Key.Left or Key.Right) { e.Handled = true; await TravelAsync(key == Key.Left ? -1 : 1); }
        else if (key == Key.F5) { e.Handled = true; await ReloadAsync(); }
        else if (key == Key.Escape && Model.Loading) { e.Handled = true; CancelReading(); }
        else if (Files.IsKeyboardFocusWithin) await FileKeysAsync(e, key, control);
    }

    private void OptionsClick(object sender, RoutedEventArgs e)
    {
        var button = (Button)sender;
        var menu = new ContextMenu { PlacementTarget = button };
        AddMenu(menu, Model.ShowHidden ? "隠し項目を非表示" : "隠し項目を表示", async () =>
        {
            Model.ShowHidden = !Model.ShowHidden;
            await ReloadAsync();
        });
        AddMenu(menu, restoreSession ? "起動時のタブ復元を無効化" : "起動時のタブ復元を有効化", () =>
        {
            restoreSession = !restoreSession;
            Model.Status = restoreSession ? "次回起動時にタブを復元します" : "次回起動時はホームを開きます";
        });
        if (Model.Active is { } tab) AddMenu(menu, "このフォルダーをお気に入りに追加", () => AddFavorite(tab.Path));
        menu.IsOpen = true;
    }

    private static void AddMenu(ContextMenu menu, string text, Action callback, bool enabled = true)
    {
        var item = new MenuItem { Header = text, IsEnabled = enabled };
        item.Click += (_, _) => callback();
        menu.Items.Add(item);
    }

    private string? AskText(string title, string initial)
    {
        var text = new TextBox { Text = initial, Height = 32, MaxLength = 255, Margin = new Thickness(0, 0, 0, 12) };
        var panel = new StackPanel { Margin = new Thickness(16) };
        var dialog = new Window { Owner = this, Title = title, Width = 440, SizeToContent = SizeToContent.Height,
            WindowStartupLocation = WindowStartupLocation.CenterOwner, ResizeMode = ResizeMode.NoResize, Content = panel };
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        var ok = new Button { Content = "OK", IsDefault = true, MinWidth = 84, Margin = new Thickness(0, 0, 8, 0) };
        ok.Click += (_, _) => dialog.DialogResult = true;
        buttons.Children.Add(ok);
        buttons.Children.Add(new Button { Content = "キャンセル", IsCancel = true, MinWidth = 84 });
        panel.Children.Add(text);
        panel.Children.Add(buttons);
        dialog.Loaded += (_, _) => { text.Focus(); text.SelectAll(); };
        return dialog.ShowDialog() == true ? text.Text : null;
    }

    private static bool BeyondDrag(Point start, Point current) =>
        Math.Abs(start.X - current.X) >= SystemParameters.MinimumHorizontalDragDistance ||
        Math.Abs(start.Y - current.Y) >= SystemParameters.MinimumVerticalDragDistance;

    private void ApplyTheme()
    {
        if (!SystemParameters.HighContrast) return;
        foreach (var key in new[] { "Surface", "Chrome" }) Application.Current.Resources[key] = SystemColors.WindowBrush;
        foreach (var key in new[] { "Ink", "Muted", "Line", "Accent" }) Application.Current.Resources[key] = SystemColors.WindowTextBrush;
        foreach (var key in new[] { "Selected", "Hover" }) Application.Current.Resources[key] = SystemColors.ControlBrush;
    }
}
