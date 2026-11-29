// Array and allocation workload for the LLVM tier.  Element loads/stores,
// array allocation and "new" are delegated to the interpreter one instruction
// at a time; the surrounding integer and control flow code is compiled.
public class JitArrayOps
{
    static int ints(int n)
    {
        int[] a = new int[n];
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = i * 3;
            sum += a[i];
        }
        return sum;
    }

    static long longs(int n)
    {
        long[] a = new long[n];
        long sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = i * 1000000000L;
            sum += a[i];
        }
        return sum;
    }

    static int bytes(byte[] a)
    {
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = (byte) (i + 1);
            sum += a[i];
        }
        return sum;
    }

    static int shorts(short[] a)
    {
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = (short) (i * 100);
            sum += a[i];
        }
        return sum;
    }

    static int chars(char[] a)
    {
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = (char) ('a' + i);
            sum += a[i];
        }
        return sum;
    }

    static int bools(boolean[] a)
    {
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = (i % 2) == 0;
            if (a[i])
            {
                sum += i;
            }
        }
        return sum;
    }

    static double doubles(double[] a)
    {
        double sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = i * 0.5;
            sum += a[i];
        }
        return sum;
    }

    static float floats(float[] a)
    {
        float sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            a[i] = i * 1.5f;
            sum += a[i];
        }
        return sum;
    }

    static String objects()
    {
        String[] a = new String[3];
        a[0] = "x";
        a[1] = "y";
        a[2] = "z";
        return a[0] + a[1] + a[2] + a.length;
    }

    static int twoD()
    {
        int[][] m = new int[3][4];
        m[1][2] = 7;
        return m.length * 100 + m[1][2] + m[0].length;
    }

    static int sum(int[] a)
    {
        int sum = 0;
        for (int i = 0; i < a.length; i++)
        {
            sum += a[i];
        }
        return sum;
    }

    static int bounds(int[] a)
    {
        try
        {
            return a[a.length];
        }
        catch (ArrayIndexOutOfBoundsException expected)
        {
            return -1;
        }
    }

    static int npe(int[] a)
    {
        try
        {
            return a[0];
        }
        catch (NullPointerException expected)
        {
            return -2;
        }
    }

    static String fresh()
    {
        return new String("new").toUpperCase();
    }

    public static void main(String[] args)
    {
        int i = ints(6);
        long l = longs(5);
        int b = bytes(new byte[4]);
        int s = shorts(new short[3]);
        int c = chars(new char[3]);
        int z = bools(new boolean[4]);
        double d = doubles(new double[4]);
        float f = floats(new float[3]);
        String o = objects();
        int t = twoD();
        int pick = sum(new int[] {1, 2, 3, 4});
        int bad = bounds(new int[2]);
        int nul = npe(null);
        String nw = fresh();
        System.out.println("array i=" + i + " l=" + l + " b=" + b + " s=" + s +
                           " c=" + c + " z=" + z + " d=" + d + " f=" + f +
                           " o=" + o + " t=" + t + " pick=" + pick +
                           " bad=" + bad + " nul=" + nul + " fresh=" + nw);
        if (i == 45 && l == 10000000000L && b == 10 && s == 300 && c == 294 &&
            z == 2 && d == 3.0 && f == 4.5 && o.equals("xyz3") && t == 311 &&
            pick == 10 && bad == -1 && nul == -2 && nw.equals("NEW"))
        {
            System.out.println("array: ok");
        }
        else
        {
            System.out.println("array: FAIL");
        }
    }
}