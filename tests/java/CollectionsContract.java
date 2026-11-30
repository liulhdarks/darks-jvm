import java.util.*;

// The List/Map/Set family must agree on content equality in both directions:
// a.equals(b) == b.equals(a) and equal contents hash the same, whichever
// implementation is on either side.  A one-sided implementation is what broke
// the Spring Boot startup before (an actuator endpoint list compared by content
// against a list compared by identity), so every pair here is checked both
// ways.
public class CollectionsContract
{
    static int failures;

    static void check(String what, boolean value)
    {
        if (!value)
        {
            failures++;
            System.out.println("FAIL " + what);
        }
    }

    static void group(String title, Object[] items)
    {
        for (int i = 0; i < items.length; i++)
        {
            for (int j = 0; j < items.length; j++)
            {
                check(title + " equals[" + i + "->" + j + "] " + items[i] +
                    " / " + items[j], items[i].equals(items[j]));
                check(title + " hashCode[" + i + "->" + j + "] " + items[i] +
                    " / " + items[j],
                    items[i].hashCode() == items[j].hashCode());
            }
        }
    }

    static void apart(String title, Object a, Object b)
    {
        check(title + " a.equals(b)", !a.equals(b));
        check(title + " b.equals(a)", !b.equals(a));
    }

    static List<Integer> list(Integer... values)
    {
        List<Integer> result = new ArrayList<Integer>();
        for (int i = 0; i < values.length; i++)
        {
            result.add(values[i]);
        }
        return result;
    }

    static Map<String, Integer> single(String k, Integer v)
    {
        Map<String, Integer> result = new HashMap<String, Integer>();
        result.put(k, v);
        return result;
    }

    static Map<String, Integer> map(String k1, Integer v1, String k2, Integer v2)
    {
        Map<String, Integer> result = new HashMap<String, Integer>();
        result.put(k1, v1);
        result.put(k2, v2);
        return result;
    }

    public static void main(String[] args)
    {
        // ---- List: equal contents across implementations ----
        List<Integer> two = list(1, 2);
        Vector<Integer> vector = new Vector<Integer>();
        vector.addAll(two);
        Stack<Integer> stack = new Stack<Integer>();
        stack.push(1);
        stack.push(2);
        group("list2", new Object[] {
            new ArrayList<Integer>(two),
            new LinkedList<Integer>(two),
            vector,
            stack,
            Arrays.asList(1, 2),
            Collections.unmodifiableList(two),
            Collections.synchronizedList(list(1, 2))
        });

        List<Integer> one = list(7);
        group("list1", new Object[] {
            new ArrayList<Integer>(one),
            new LinkedList<Integer>(one),
            Collections.singletonList(7),
            Arrays.asList(7),
            Collections.unmodifiableList(one)
        });

        group("list0", new Object[] {
            new ArrayList<Integer>(),
            new LinkedList<Integer>(),
            new Vector<Integer>(),
            new Stack<Integer>(),
            Collections.emptyList(),
            Arrays.asList(),
            Collections.unmodifiableList(new ArrayList<Integer>())
        });

        // ---- Map ----
        Map<String, Integer> pairs = map("a", 1, "b", 2);
        group("map2", new Object[] {
            new HashMap<String, Integer>(pairs),
            new LinkedHashMap<String, Integer>(pairs),
            new TreeMap<String, Integer>(pairs),
            new Hashtable<String, Integer>(pairs),
            Collections.unmodifiableMap(pairs)
        });

        group("map1", new Object[] {
            single("k", 9),
            Collections.singletonMap("k", 9),
            Collections.unmodifiableMap(single("k", 9))
        });

        group("map0", new Object[] {
            new HashMap<String, Integer>(),
            new TreeMap<String, Integer>(),
            new Hashtable<String, Integer>(),
            Collections.emptyMap(),
            Collections.unmodifiableMap(new HashMap<String, Integer>())
        });

        // ---- Set ----
        Set<Integer> fromMap = Collections.newSetFromMap(
            new HashMap<Integer, Boolean>());
        fromMap.addAll(list(1, 2));
        group("set2", new Object[] {
            new HashSet<Integer>(list(1, 2)),
            new TreeSet<Integer>(list(1, 2)),
            new LinkedHashSet<Integer>(list(1, 2)),
            fromMap,
            Collections.unmodifiableSet(new HashSet<Integer>(list(1, 2)))
        });
        group("set1", new Object[] {
            new HashSet<Integer>(list(7)),
            new TreeSet<Integer>(list(7)),
            Collections.singleton(7),
            Collections.unmodifiableSet(new HashSet<Integer>(list(7)))
        });
        group("set0", new Object[] {
            new HashSet<Integer>(),
            new TreeSet<Integer>(),
            Collections.emptySet(),
            Collections.unmodifiableSet(new HashSet<Integer>())
        });

        // ---- Different contents must stay different, both ways ----
        apart("order", Arrays.asList(1, 2), Arrays.asList(2, 1));
        apart("length", Arrays.asList(1, 2), Arrays.asList(1));
        apart("value", map("a", 1, "b", 2), map("a", 1, "b", 3));
        apart("keys", map("a", 1, "b", 2), map("a", 1, "c", 2));
        apart("subset", new HashSet<Integer>(list(1, 2)),
            new HashSet<Integer>(list(1)));
        apart("cross list/set", Arrays.asList(1, 2),
            new HashSet<Integer>(list(1, 2)));
        apart("cross list/map", Arrays.asList(1, 2), map("a", 1, "b", 2));

        // ---- Hash based lookup uses the content semantics ----
        Set<List<Integer>> set = new HashSet<List<Integer>>();
        set.add(new ArrayList<Integer>(two));
        check("set contains linked", set.contains(new LinkedList<Integer>(two)));
        check("set remove linked", set.remove(new LinkedList<Integer>(two)));
        check("set empty after remove", set.isEmpty());

        Map<List<Integer>, String> byList = new HashMap<List<Integer>, String>();
        byList.put(new ArrayList<Integer>(two), "two");
        check("map get linked", "two".equals(byList.get(new LinkedList<Integer>(two))));
        check("map contains linked", byList.containsKey(new LinkedList<Integer>(two)));
        check("map remove linked",
            "two".equals(byList.remove(new LinkedList<Integer>(two))));
        check("map empty after remove", byList.isEmpty());

        // ---- indexOf/lastIndexOf across implementations ----
        List<Integer> mixed = new LinkedList<Integer>();
        mixed.add(5);
        mixed.add(9);
        mixed.add(5);
        check("indexOf", mixed.indexOf(9) == 1);
        check("lastIndexOf", mixed.lastIndexOf(5) == 2);
        check("arrayList indexOf", new ArrayList<Integer>(mixed).indexOf(9) == 1);

        if (failures == 0)
        {
            System.out.println("collections: ok");
        }
        else
        {
            System.out.println("collections: FAIL " + failures);
        }
    }
}
