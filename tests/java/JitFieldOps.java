// Field and constant workload for the LLVM tier.  Every method here stays in
// the supported subset: field and constant access, casts, arraylength and
// invokes are delegated to the interpreter for one instruction at a time, the
// surrounding integer and control flow code is compiled.
public class JitFieldOps
{
    static int staticCount = 7;

    int value;

    static int statics()
    {
        staticCount = staticCount + 1;
        return staticCount;
    }

    static int readStatic()
    {
        return staticCount;
    }

    int fields(int delta)
    {
        value = value + delta;
        return value;
    }

    int readValue()
    {
        return value;
    }

    static int lengthOf(int[] data)
    {
        return data.length;
    }

    static int constLen()
    {
        String label = "field-ops";
        return label.length();
    }

    static int bigConst()
    {
        int base = 100000;
        return base + 7;
    }

    static int count(Object target)
    {
        try
        {
            int[] data = (int[]) target;
            return data.length;
        }
        catch (ClassCastException expected)
        {
            return -1;
        }
    }

    static int probe(Object target)
    {
        if (target instanceof int[])
        {
            return ((int[]) target).length;
        }
        return -2;
    }

    static int guardNull(JitFieldOps target)
    {
        try
        {
            return target.value;
        }
        catch (NullPointerException expected)
        {
            return -3;
        }
    }

    public static void main(String[] args)
    {
        JitFieldOps ops = new JitFieldOps();
        int s1 = statics();
        int s2 = statics();
        int read = readStatic();
        ops.fields(4);
        int f = ops.fields(6);
        int rv = ops.readValue();
        int len = lengthOf(new int[7]);
        int constLen = constLen();
        int big = bigConst();
        int cast = count(new int[5]);
        int bad = count("text");
        int inst = probe(new int[3]);
        int nope = probe("text");
        int npe = guardNull(null);
        System.out.println("fields s=" + s1 + "," + s2 + "," + read + " f=" + f +
                           " rv=" + rv + " len=" + len + " const=" + constLen +
                           " big=" + big + " cast=" + cast + "," + bad +
                           " inst=" + inst + "," + nope + " npe=" + npe);
        if (s1 == 8 && s2 == 9 && read == 9 && f == 10 && rv == 10 && len == 7 &&
            constLen == 9 && big == 100007 && cast == 5 && bad == -1 &&
            inst == 3 && nope == -2 && npe == -3)
        {
            System.out.println("fields: ok");
        }
        else
        {
            System.out.println("fields: FAIL");
        }
    }
}