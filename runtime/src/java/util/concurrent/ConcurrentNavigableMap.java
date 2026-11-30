package java.util.concurrent;

import java.util.NavigableMap;

/**
 * A {@link NavigableMap} with thread-safe atomic operations.  Jackson's
 * container fallback table names this interface, so the runtime has to
 * provide the type even though the atomic methods live on ConcurrentMap.
 */
public interface ConcurrentNavigableMap<K, V>
    extends ConcurrentMap<K, V>, NavigableMap<K, V>
{
}
