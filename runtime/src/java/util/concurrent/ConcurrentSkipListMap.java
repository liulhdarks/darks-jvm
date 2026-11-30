package java.util.concurrent;

import java.util.Comparator;
import java.util.Map;
import java.util.SortedMap;
import java.util.TreeMap;

/**
 * Sorted map with the atomic operations Jackson's fallback table expects.
 * Ordering and storage come from TreeMap; the atomic methods are
 * synchronized, which is enough for the configuration-property uses in this
 * runtime.
 */
public class ConcurrentSkipListMap<K, V> extends TreeMap<K, V>
    implements ConcurrentNavigableMap<K, V>
{
    public ConcurrentSkipListMap()
    {
        super();
    }

    public ConcurrentSkipListMap(Comparator<? super K> comparator)
    {
        super(comparator);
    }

    public ConcurrentSkipListMap(Map<? extends K, ? extends V> values)
    {
        super(values);
    }

    public ConcurrentSkipListMap(SortedMap<K, ? extends V> values)
    {
        super();
        if (values == null)
        {
            throw new NullPointerException();
        }
        putAll(values);
    }

    public synchronized V putIfAbsent(K key, V value)
    {
        V existing = get(key);
        if (existing == null)
        {
            put(key, value);
        }
        return existing;
    }

    public synchronized boolean remove(Object key, Object value)
    {
        if (!containsKey(key))
        {
            return false;
        }
        V current = get(key);
        if (current == null ? value != null : !current.equals(value))
        {
            return false;
        }
        remove(key);
        return true;
    }

    public synchronized boolean replace(K key, V oldValue, V newValue)
    {
        if (!containsKey(key))
        {
            return false;
        }
        V current = get(key);
        if (current == null ? oldValue != null : !current.equals(oldValue))
        {
            return false;
        }
        put(key, newValue);
        return true;
    }

    public synchronized V replace(K key, V value)
    {
        if (!containsKey(key))
        {
            return null;
        }
        return put(key, value);
    }
}
