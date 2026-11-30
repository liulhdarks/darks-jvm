package java.util;

// Content equality (equals/hashCode) shared by the collection classes that do
// not extend AbstractList, AbstractMap or AbstractSet.  The algorithms are the
// ones those abstract classes implement, so two implementations that hold
// equal contents agree in both directions and hash to the same value.  Public
// only so java.util.concurrent can reuse it; it is not part of the supported
// API.
public final class CollectionSupport
{
    private CollectionSupport()
    {
    }

    public static boolean listEquals(List<?> self, Object other)
    {
        if (other == self)
        {
            return true;
        }
        if (!(other instanceof List))
        {
            return false;
        }
        List<?> them = (List<?>)other;
        if (them.size() != self.size())
        {
            return false;
        }
        Iterator<?> mine = self.iterator();
        Iterator<?> theirs = them.iterator();
        while (mine.hasNext() && theirs.hasNext())
        {
            Object a = mine.next();
            Object b = theirs.next();
            if (!(a == null ? b == null : a.equals(b)))
            {
                return false;
            }
        }
        return !(mine.hasNext() || theirs.hasNext());
    }

    public static int listHash(List<?> self)
    {
        int hash = 1;
        Iterator<?> it = self.iterator();
        while (it.hasNext())
        {
            Object element = it.next();
            hash = 31 * hash + (element == null ? 0 : element.hashCode());
        }
        return hash;
    }

    public static boolean mapEquals(Map<?, ?> self, Object other)
    {
        if (other == self)
        {
            return true;
        }
        if (!(other instanceof Map))
        {
            return false;
        }
        Map<?, ?> them = (Map<?, ?>)other;
        if (them.size() != self.size())
        {
            return false;
        }
        try
        {
            Iterator<?> it = self.entrySet().iterator();
            while (it.hasNext())
            {
                Map.Entry<?, ?> entry = (Map.Entry<?, ?>)it.next();
                Object key = entry.getKey();
                Object value = entry.getValue();
                if (value == null)
                {
                    if (!(them.get(key) == null && them.containsKey(key)))
                    {
                        return false;
                    }
                }
                else if (!value.equals(them.get(key)))
                {
                    return false;
                }
            }
        }
        catch (ClassCastException e)
        {
            return false;
        }
        catch (NullPointerException e)
        {
            return false;
        }
        return true;
    }

    public static int mapHash(Map<?, ?> self)
    {
        int result = 0;
        Iterator<?> it = self.entrySet().iterator();
        while (it.hasNext())
        {
            Map.Entry<?, ?> entry = (Map.Entry<?, ?>)it.next();
            result += entry.hashCode();
        }
        return result;
    }

    public static boolean setEquals(Set<?> self, Object other)
    {
        if (other == self)
        {
            return true;
        }
        if (!(other instanceof Set))
        {
            return false;
        }
        Set<?> them = (Set<?>)other;
        if (them.size() != self.size())
        {
            return false;
        }
        try
        {
            Iterator<?> it = them.iterator();
            while (it.hasNext())
            {
                if (!self.contains(it.next()))
                {
                    return false;
                }
            }
        }
        catch (ClassCastException e)
        {
            return false;
        }
        catch (NullPointerException e)
        {
            return false;
        }
        return true;
    }

    public static int setHash(Set<?> self)
    {
        int result = 0;
        Iterator<?> it = self.iterator();
        while (it.hasNext())
        {
            Object element = it.next();
            if (element != null)
            {
                result += element.hashCode();
            }
        }
        return result;
    }
}
