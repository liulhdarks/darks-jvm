package java.util;

public interface List<E> extends Collection<E>
{
    E get(int index);

    E set(int index, E value);

    void add(int index, E value);

    E remove(int index);

    int indexOf(Object value);

    boolean addAll(Collection<? extends E> values);

    boolean addAll(int index, Collection<? extends E> values);

    int lastIndexOf(Object value);

    ListIterator<E> listIterator();

    ListIterator<E> listIterator(int index);

    default List<E> subList(int fromIndex, int toIndex)
    {
        if (fromIndex < 0 || toIndex > size() || fromIndex > toIndex)
        {
            throw new IndexOutOfBoundsException();
        }
        ArrayList<E> copy = new ArrayList<E>(toIndex - fromIndex);
        for (int i = fromIndex; i < toIndex; i++)
        {
            copy.add(get(i));
        }
        return copy;
    }

    default void sort(Comparator<? super E> comparator)
    {
        Object[] values = toArray();
        Arrays.sort(values, (Comparator)comparator);
        for (int i = 0; i < values.length; i++)
        {
            set(i, (E)values[i]);
        }
    }

    static <E> List<E> of()
    {
        return ImmutableCollections.<E>list();
    }

    static <E> List<E> of(E e1)
    {
        return ImmutableCollections.<E>list(e1);
    }

    static <E> List<E> of(E e1, E e2)
    {
        return ImmutableCollections.<E>list(e1, e2);
    }

    static <E> List<E> of(E e1, E e2, E e3)
    {
        return ImmutableCollections.<E>list(e1, e2, e3);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5, E e6)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5, e6);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5, E e6, E e7)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5, e6, e7);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5, E e6, E e7, E e8)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5, e6, e7, e8);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5, E e6, E e7, E e8, E e9)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5, e6, e7, e8, e9);
    }

    static <E> List<E> of(E e1, E e2, E e3, E e4, E e5, E e6, E e7, E e8, E e9, E e10)
    {
        return ImmutableCollections.<E>list(e1, e2, e3, e4, e5, e6, e7, e8, e9, e10);
    }

    static <E> List<E> of(E... elements)
    {
        return ImmutableCollections.<E>list(elements);
    }
}
