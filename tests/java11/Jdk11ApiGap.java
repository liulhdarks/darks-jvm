import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.stream.Collectors;
import java.util.stream.Stream;
import java.util.function.Function;

// Java 9/11 convenience APIs that the runtime used to lack: the immutable
// collection factories, Path.of, readAllBytes/readString and the unmodifiable
// collectors.  Compiled with --release 11 so javac binds the exact JDK
// signatures that applications compiled against a real JDK call.
public class Jdk11ApiGap
{
    private static int checks;
    private static int failures;

    private static void check(String name, boolean condition)
    {
        checks++;
        if (!condition)
        {
            failures++;
            System.out.println("FAIL " + name);
        }
    }

    private static boolean immutableList(List<String> list)
    {
        try
        {
            list.add("x");
        }
        catch (UnsupportedOperationException expected)
        {
            return true;
        }
        return false;
    }

    private static boolean immutableSet(Set<Integer> set)
    {
        try
        {
            set.add(Integer.valueOf(9));
        }
        catch (UnsupportedOperationException expected)
        {
            return true;
        }
        return false;
    }

    private static boolean immutableMap(Map<String, Integer> map)
    {
        try
        {
            map.put("z", Integer.valueOf(9));
        }
        catch (UnsupportedOperationException expected)
        {
            return true;
        }
        return false;
    }

    private static boolean nullListElement()
    {
        try
        {
            List.of((String) null);
        }
        catch (NullPointerException expected)
        {
            return true;
        }
        return false;
    }

    private static boolean duplicateSetElement()
    {
        try
        {
            Set.of("a", "a");
        }
        catch (IllegalArgumentException expected)
        {
            return true;
        }
        return false;
    }

    private static boolean duplicateMapKey()
    {
        try
        {
            Map.of("a", Integer.valueOf(1), "a", Integer.valueOf(2));
        }
        catch (IllegalArgumentException expected)
        {
            return true;
        }
        return false;
    }

    public static void main(String[] args) throws Exception
    {
        List<String> list = List.of("a", "b", "c");
        check("List.of size", list.size() == 3);
        check("List.of get", "b".equals(list.get(1)));
        check("List.of immutable", immutableList(list));
        check("List.of null", nullListElement());
        check("List.of empty", List.of().size() == 0);
        check("List.of varargs", List.of("a", "b", "c", "d", "e", "f",
            "g", "h", "i", "j", "k").size() == 11);

        Set<String> set = Set.of("x", "y");
        check("Set.of size", set.size() == 2 && set.contains("x"));
        check("Set.of immutable", immutableSet(Set.of(Integer.valueOf(1))));
        check("Set.of duplicate", duplicateSetElement());
        check("Set.of empty", Set.of().size() == 0);

        Map<String, Integer> map = Map.of("a", Integer.valueOf(1),
            "b", Integer.valueOf(2));
        check("Map.of size", map.size() == 2);
        check("Map.of get", Integer.valueOf(2).equals(map.get("b")));
        check("Map.of immutable", immutableMap(map));
        check("Map.of duplicate", duplicateMapKey());
        check("Map.of empty", Map.of().size() == 0);
        Map<String, Integer> entries = Map.ofEntries(
            Map.entry("k", Integer.valueOf(3)));
        check("Map.ofEntries", Integer.valueOf(3).equals(entries.get("k")));

        Path path = Path.of("target", "jdk11-api.txt");
        check("Path.of", "target/jdk11-api.txt".equals(path.toString()));

        Path file = Files.createTempFile("darks-jdk11-", ".txt");
        OutputStream out = Files.newOutputStream(file);
        out.write("hello jdk11".getBytes(StandardCharsets.UTF_8));
        out.close();
        byte[] bytes = Files.readAllBytes(file);
        check("Files.readAllBytes", bytes.length == 11);
        check("Files.readString", "hello jdk11".equals(Files.readString(file)));
        InputStream in = Files.newInputStream(file);
        byte[] streamed = in.readAllBytes();
        in.close();
        check("InputStream.readAllBytes", streamed.length == 11);
        Files.deleteIfExists(file);

        List<Integer> ul = Stream.of(Integer.valueOf(1), Integer.valueOf(2),
            Integer.valueOf(3)).collect(Collectors.toUnmodifiableList());
        check("toUnmodifiableList", ul.size() == 3 &&
            Integer.valueOf(3).equals(ul.get(2)));
        check("toUnmodifiableList immutable", immutableIntList(ul));
        Set<Integer> us = Stream.of(Integer.valueOf(1), Integer.valueOf(2))
            .collect(Collectors.toUnmodifiableSet());
        check("toUnmodifiableSet", us.size() == 2 && us.contains(Integer.valueOf(1)));
        check("toUnmodifiableSet immutable", immutableSet(us));
        Map<String, Integer> um = Stream.of("a", "bb").collect(
            Collectors.toUnmodifiableMap(new Function<String, String>()
            {
                public String apply(String value)
                {
                    return value;
                }
            }, new Function<String, Integer>()
            {
                public Integer apply(String value)
                {
                    return Integer.valueOf(value.length());
                }
            }));
        check("toUnmodifiableMap", Integer.valueOf(2).equals(um.get("bb")));
        check("toUnmodifiableMap immutable", immutableMap(um));

        System.out.println("jdk11 api gap checks=" + checks + " failures=" + failures);
        if (failures == 0)
        {
            System.out.println("jdk11 api gap: ok");
        }
    }

    private static boolean immutableIntList(List<Integer> list)
    {
        try
        {
            list.set(0, Integer.valueOf(9));
        }
        catch (UnsupportedOperationException expected)
        {
            return true;
        }
        return false;
    }
}
