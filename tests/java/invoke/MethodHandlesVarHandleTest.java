import java.lang.invoke.MethodHandle;
import java.lang.invoke.MethodHandles;
import java.lang.invoke.MethodType;
import java.lang.invoke.VarHandle;
import java.lang.reflect.Method;

// Exercises the signature-polymorphic interpreter path for MethodHandle and
// VarHandle call sites, plus the reflection backed handle implementations.
public class MethodHandlesVarHandleTest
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

    public static void main(String[] args) throws Throwable
    {
        MethodHandles.Lookup lookup = MethodHandles.lookup();

        // ---- static methods ------------------------------------------------
        MethodHandle add = lookup.findStatic(MhHolder.class, "add",
            MethodType.methodType(int.class, int.class, int.class));
        int sum = (int) add.invokeExact(20, 22);
        check("static invokeExact int", sum == 42);
        Object boxedSum = add.invokeExact(1, 2);
        check("static invokeExact Object", Integer.valueOf(3).equals(boxedSum));
        Object invoked = add.invoke(5, 6);
        check("static invoke", Integer.valueOf(11).equals(invoked));
        Object viaArgs = add.invokeWithArguments(
            new Object[] { Integer.valueOf(7), Integer.valueOf(8) });
        check("static invokeWithArguments array",
              Integer.valueOf(15).equals(viaArgs));
        Object viaObjectArgs = add.invokeExact((Object) Integer.valueOf(3),
                                               (Object) Integer.valueOf(4));
        check("static boxed arguments", Integer.valueOf(7).equals(viaObjectArgs));

        MethodHandle addLong = lookup.findStatic(MhHolder.class, "addLong",
            MethodType.methodType(long.class, long.class, long.class));
        long longSum = (long) addLong.invokeExact(4000000000L, 5000000000L);
        check("static long invokeExact", longSum == 9000000000L);

        MethodHandle half = lookup.findStatic(MhHolder.class, "half",
            MethodType.methodType(double.class, double.class));
        double halfValue = (double) half.invokeExact(9.0d);
        check("static double invokeExact", halfValue == 4.5d);

        MethodHandle greet = lookup.findStatic(MhHolder.class, "greet",
            MethodType.methodType(String.class, String.class));
        String greeting = (String) greet.invokeExact("bob");
        check("static string invokeExact", "hi bob".equals(greeting));

        // ---- virtual and bound handles -------------------------------------
        MhHolder holder = new MhHolder(10);
        MethodHandle instanceAdd = lookup.findVirtual(MhHolder.class,
            "instanceAdd", MethodType.methodType(int.class, MhHolder.class,
                                                  int.class));
        int virtualResult = (int) instanceAdd.invokeExact(holder, 5);
        check("virtual invokeExact", virtualResult == 15);

        MethodHandle bound = instanceAdd.bindTo(holder);
        check("bindTo drops receiver",
              bound.type().parameterCount() == 1
                  && bound.type().parameterType(0) == int.class);
        int boundResult = (int) bound.invokeExact(1);
        check("bound invokeExact", boundResult == 11);

        MethodHandle constructor = lookup.findConstructor(MhHolder.class,
            MethodType.methodType(void.class, int.class));
        MhHolder built = (MhHolder) constructor.invokeExact(9);
        check("constructor invokeExact", built.value == 9);

        // ---- field handles --------------------------------------------------
        MethodHandle getter = lookup.findGetter(MhHolder.class, "value",
                                                int.class);
        int fieldValue = (int) getter.invokeExact(holder);
        check("field getter", fieldValue == 10);
        MethodHandle setter = lookup.findSetter(MhHolder.class, "value",
                                                int.class);
        setter.invokeExact(holder, 33);
        check("field setter", holder.value == 33);
        MethodHandle staticGetter = lookup.findStaticGetter(MhHolder.class,
            "staticText", String.class);
        String staticText = (String) staticGetter.invokeExact();
        check("static field getter", "init".equals(staticText));
        MethodHandle staticSetter = lookup.findStaticSetter(MhHolder.class,
            "staticText", String.class);
        staticSetter.invokeExact("changed");
        check("static field setter", "changed".equals(MhHolder.staticText));

        // ---- unreflect ------------------------------------------------------
        Method reflectAdd = MhHolder.class.getDeclaredMethod("add",
            new Class[] { int.class, int.class });
        MethodHandle unreflected = lookup.unreflect(reflectAdd);
        int unreflectedResult = (int) unreflected.invokeExact(3, 4);
        check("unreflect invokeExact", unreflectedResult == 7);

        // ---- array variable handle -----------------------------------------
        VarHandle arrayHandle = MethodHandles.arrayElementVarHandle(
            int[].class);
        int[] values = new int[] { 1, 2, 3 };
        int element = (int) arrayHandle.get(values, 1);
        check("array get", element == 2);
        arrayHandle.set(values, 1, 20);
        check("array set", values[1] == 20);
        boolean cas = (boolean) arrayHandle.compareAndSet(values, 1, 20, 21);
        check("array compareAndSet", cas && values[1] == 21);
        boolean failedCas = (boolean) arrayHandle.compareAndSet(values, 1, 99, 100);
        check("array compareAndSet failure", !failedCas && values[1] == 21);
        int previous = (int) arrayHandle.getAndAdd(values, 2, 5);
        check("array getAndAdd", previous == 3 && values[2] == 8);
        int previousSet = (int) arrayHandle.getAndSet(values, 0, 9);
        check("array getAndSet", previousSet == 1 && values[0] == 9);
        int exchanged = (int) arrayHandle.compareAndExchange(values, 0, 9, 10);
        check("array compareAndExchange", exchanged == 9 && values[0] == 10);
        Object volatileValue = arrayHandle.getVolatile(values, 0);
        check("array getVolatile", Integer.valueOf(10).equals(volatileValue));
        int orPrevious = (int) arrayHandle.getAndBitwiseOr(values, 2, 1);
        check("array getAndBitwiseOr", orPrevious == 8 && values[2] == 9);

        // ---- field variable handle -----------------------------------------
        VarHandle fieldHandle = lookup.findVarHandle(MhHolder.class, "value",
                                                     int.class);
        int fieldRead = (int) fieldHandle.get(holder);
        check("field varhandle get", fieldRead == 33);
        fieldHandle.set(holder, 77);
        check("field varhandle set", holder.value == 77);
        boolean fieldCas = (boolean) fieldHandle.compareAndSet(holder, 77, 78);
        check("field varhandle compareAndSet", fieldCas && holder.value == 78);
        int fieldPrevious = (int) fieldHandle.getAndAdd(holder, 2);
        check("field varhandle getAndAdd", fieldPrevious == 78
              && holder.value == 80);

        // ---- static field variable handle ----------------------------------
        VarHandle staticHandle = lookup.findStaticVarHandle(MhHolder.class,
            "staticInt", int.class);
        MhHolder.staticInt = 5;
        int staticRead = (int) staticHandle.get();
        check("static varhandle get", staticRead == 5);
        staticHandle.set(7);
        check("static varhandle set", MhHolder.staticInt == 7);

        // ---- atomic updates from several threads ---------------------------
        MhHolder.staticInt = 0;
        final VarHandle shared = staticHandle;
        Thread[] workers = new Thread[4];
        for (int i = 0; i < workers.length; i++)
        {
            workers[i] = new Thread(new Runnable() {
                public void run()
                {
                    for (int k = 0; k < 250; k++)
                    {
                        shared.getAndAdd(1);
                    }
                }
            });
        }
        for (int i = 0; i < workers.length; i++)
        {
            workers[i].start();
        }
        for (int i = 0; i < workers.length; i++)
        {
            workers[i].join();
        }
        check("static varhandle atomic increments", MhHolder.staticInt == 1000);

        System.out.println("methodhandles varhandle: ok checks=" + checks
                           + " failures=" + failures);
        if (failures != 0)
        {
            System.exit(1);
        }
    }
}

class MhHolder
{
    public static int staticInt;
    public static String staticText = "init";
    public int value;

    MhHolder(int value)
    {
        this.value = value;
    }

    public static int add(int a, int b)
    {
        return a + b;
    }

    public static long addLong(long a, long b)
    {
        return a + b;
    }

    public static double half(double value)
    {
        return value / 2.0d;
    }

    public static String greet(String who)
    {
        return "hi " + who;
    }

    public int instanceAdd(int amount)
    {
        return value + amount;
    }
}
