using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using LightExplorer.Core;
using LightExplorer.Infrastructure;

namespace LightExplorer.App;

internal sealed partial class BrowserModel(DirectoryReader reader) : ObservableObject
{
    public DirectoryReader Reader { get; } = reader;
    public ObservableCollection<TabState> Tabs { get; } = [];
    public ObservableCollection<TreeNode> Roots { get; } = [];
    [ObservableProperty] private TabState? active;
    [ObservableProperty] private string address = "";
    [ObservableProperty] private string query = "";
    [ObservableProperty] private string status = "準備中";
    [ObservableProperty] private string selectionInfo = "";
    [ObservableProperty] private bool loading;
    [ObservableProperty] private bool showHidden;
    public FileRow[] Rows { get; set; } = [];
}

internal sealed partial class TreeNode(string title, string? path = null) : ObservableObject
{
    public string Title { get; } = title;
    public string? Path { get; } = path;
    public ObservableCollection<TreeNode> Children { get; } = [];
    [ObservableProperty] private bool expanded;
    [ObservableProperty] private bool selected;
    public bool Loaded { get; set; }

    public static TreeNode Folder(string title, string path)
    {
        var node = new TreeNode(title, path);
        node.Children.Add(new TreeNode("展開して取得"));
        return node;
    }
}
