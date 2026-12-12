namespace LightExplorer.Core;

public sealed class WeightedLru<TKey, TValue>(int capacity, long byteLimit) where TKey : notnull
{
    private int maxCount = capacity;
    private long maxBytes = byteLimit;
    private readonly Dictionary<TKey, LinkedListNode<(TKey Key, TValue Value, long Bytes)>> index = [];
    private readonly LinkedList<(TKey Key, TValue Value, long Bytes)> order = [];
    public int Count => index.Count;
    public long Bytes { get; private set; }

    public bool TryGet(TKey key, out TValue value)
    {
        if (index.TryGetValue(key, out var node))
        {
            order.Remove(node);
            order.AddFirst(node);
            value = node.Value.Value;
            return true;
        }
        value = default!;
        return false;
    }

    public void Put(TKey key, TValue value, long bytes)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(bytes);
        Remove(key);
        if (maxCount <= 0 || bytes > maxBytes) return;
        while (order.Last is { } last && (Count >= maxCount || bytes > maxBytes - Bytes))
            Remove(last.Value.Key);

        index.Add(key, order.AddFirst((key, value, bytes)));
        Bytes += bytes;
    }

    public void Remove(TKey key)
    {
        if (!index.Remove(key, out var node)) return;
        order.Remove(node);
        Bytes -= node.Value.Bytes;
    }

    public void SetLimits(int count, long bytes)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(count);
        ArgumentOutOfRangeException.ThrowIfNegative(bytes);
        maxCount = count;
        maxBytes = bytes;
        while (order.Last is { } last && (Count > maxCount || Bytes > maxBytes))
            Remove(last.Value.Key);
    }
}
