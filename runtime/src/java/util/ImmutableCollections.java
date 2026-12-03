package java.util;

// Backing store for the Java 9 immutable collection factories.  The JDK 11
// implementation (ImmutableCollections) depends on serialization hooks and
// HIDs that this runtime does not provide; the observable contract used by
// callers is the same: nulls are rejected, Set.of rejects duplicates, Map.of
// rejects duplicate keys, and every returned collection is unmodifiable.
final class ImmutableCollections
{
    private ImmutableCollections()
    {
    }

    @SafeVarargs
    static <E> List<E> list(E... elements)
    {
        if (elements == null)
        {
            throw new NullPointerException();
        }
        if (elements.length == 0)
        {
            return Collections.emptyList();
        }
        ArrayList<E> copy = new ArrayList<E>(elements.length);
        for (int i = 0; i < elements.length; i++)
        {
            if (elements[i] == null)
            {
                throw new NullPointerException("element " + i);
            }
            copy.add(elements[i]);
        }
        return Collections.unmodifiableList(copy);
    }

    @SafeVarargs
    static <E> Set<E> set(E... elements)
    {
        if (elements == null)
        {
            throw new NullPointerException();
        }
        if (elements.length == 0)
        {
            return Collections.emptySet();
        }
        HashSet<E> copy = new HashSet<E>(elements.length * 2);
        for (int i = 0; i < elements.length; i++)
        {
            E element = elements[i];
            if (element == null)
            {
                throw new NullPointerException("element " + i);
            }
            if (!copy.add(element))
            {
                throw new IllegalArgumentException("duplicate element: " + element);
            }
        }
        return Collections.unmodifiableSet(copy);
    }

    static <K, V> Map<K, V> map(Object[] pairs)
    {
        if (pairs == null)
        {
            throw new NullPointerException();
        }
        if ((pairs.length & 1) != 0)
        {
            throw new IllegalArgumentException("uneven number of arguments");
        }
        if (pairs.length == 0)
        {
            return Collections.emptyMap();
        }
        HashMap<K, V> copy = new HashMap<K, V>(pairs.length);
        for (int i = 0; i < pairs.length; i += 2)
        {
            K key = (K) pairs[i];
            V value = (V) pairs[i + 1];
            if (key == null)
            {
                throw new NullPointerException("key");
            }
            if (value == null)
            {
                throw new NullPointerException("value");
            }
            if (copy.containsKey(key))
            {
                throw new IllegalArgumentException("duplicate key: " + key);
            }
            copy.put(key, value);
        }
        return Collections.unmodifiableMap(copy);
    }

    static <K, V> Map<K, V> mapEntries(Map.Entry<? extends K, ? extends V>[] entries)
    {
        if (entries == null)
        {
            throw new NullPointerException();
        }
        if (entries.length == 0)
        {
            return Collections.emptyMap();
        }
        HashMap<K, V> copy = new HashMap<K, V>(entries.length * 2);
        for (int i = 0; i < entries.length; i++)
        {
            Map.Entry<? extends K, ? extends V> entry = entries[i];
            if (entry == null)
            {
                throw new NullPointerException("entry " + i);
            }
            K key = entry.getKey();
            V value = entry.getValue();
            if (key == null)
            {
                throw new NullPointerException("key");
            }
            if (value == null)
            {
                throw new NullPointerException("value");
            }
            if (copy.containsKey(key))
            {
                throw new IllegalArgumentException("duplicate key: " + key);
            }
            copy.put(key, value);
        }
        return Collections.unmodifiableMap(copy);
    }

    static <K, V> Map.Entry<K, V> entry(K key, V value)
    {
        if (key == null)
        {
            throw new NullPointerException("key");
        }
        if (value == null)
        {
            throw new NullPointerException("value");
        }
        return new ImmutableEntry<K, V>(key, value);
    }

    private static final class ImmutableEntry<K, V> implements Map.Entry<K, V>
    {
        private final K key;
        private final V value;

        ImmutableEntry(K key, V value)
        {
            this.key = key;
            this.value = value;
        }

        public K getKey()
        {
            return key;
        }

        public V getValue()
        {
            return value;
        }

        public V setValue(V newValue)
        {
            throw new UnsupportedOperationException("immutable entry");
        }

        public boolean equals(Object other)
        {
            if (!(other instanceof Map.Entry))
            {
                return false;
            }
            Map.Entry<?, ?> entry = (Map.Entry<?, ?>) other;
            return (key == entry.getKey() ||
                    (key != null && key.equals(entry.getKey()))) &&
                   (value == entry.getValue() ||
                    (value != null && value.equals(entry.getValue())));
        }

        public int hashCode()
        {
            return (key == null ? 0 : key.hashCode()) ^
                   (value == null ? 0 : value.hashCode());
        }
    }
}
