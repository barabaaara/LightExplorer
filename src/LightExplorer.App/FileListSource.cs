using System.Collections;
using System.Collections.Specialized;
using LightExplorer.Core;

namespace LightExplorer.App;

// Keep the WPF collection view attached to one list while swapping immutable snapshots.
internal sealed class FileListSource : IList, INotifyCollectionChanged
{
    private static readonly NotifyCollectionChangedEventArgs Reset = new(NotifyCollectionChangedAction.Reset);
    private FileRow[] rows = [];

    public event NotifyCollectionChangedEventHandler? CollectionChanged;
    public int Count => rows.Length;
    public bool IsReadOnly => true;
    public bool IsFixedSize => true;
    public bool IsSynchronized => false;
    public object SyncRoot => this;
    public object? this[int index]
    {
        get => rows[index];
        set => throw new NotSupportedException();
    }

    public void Replace(FileRow[] replacement)
    {
        rows = replacement;
        CollectionChanged?.Invoke(this, Reset);
    }

    public bool Contains(object? value) => ((IList)rows).Contains(value);
    public int IndexOf(object? value) => ((IList)rows).IndexOf(value);
    public void CopyTo(Array array, int index) => rows.CopyTo(array, index);
    public IEnumerator GetEnumerator() => rows.GetEnumerator();
    public int Add(object? value) => throw new NotSupportedException();
    public void Clear() => throw new NotSupportedException();
    public void Insert(int index, object? value) => throw new NotSupportedException();
    public void Remove(object? value) => throw new NotSupportedException();
    public void RemoveAt(int index) => throw new NotSupportedException();
}
