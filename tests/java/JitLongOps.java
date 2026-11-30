// Long/double/float workload for the LLVM tier.  Every helper stays inside the
// supported subset (no allocation, fields or calls) and exercises the wide
// operand channels: constants, local loads/stores, arithmetic, shifts,
// comparisons, returns and conversions, including the ones delegated back to
// the interpreter (idiv/irem, f2i/f2l/d2i/d2l).
public class JitLongOps
{
    static long arith(long a, long b)
    {
        long r = a * 3 + b;
        r = (r << 7) ^ (r >>> 5);
        r = r + (a & b) - (a | b) + (a ^ b);
        r = r - b * b;
        r = -r;
        return r;
    }

    static int cmp(long a, long b)
    {
        int c = 0;
        if (a < b)
        {
            c -= 1;
        }
        if (a > b)
        {
            c += 1;
        }
        if (a == b)
        {
            c += 100;
        }
        long d = a - b;
        if (d > 0)
        {
            c += 2;
        }
        else
        {
            c += 3;
        }
        if (d <= -5)
        {
            c += 7;
        }
        return c;
    }

    static long convert(int i, long l, float f, double d)
    {
        long x = i;
        int t = (int) l;
        float u = (float) l;
        double v = (double) l;
        double w = f;
        float q = (float) d;
        long s = x + t + (long) u + (long) v + (long) w + (long) q;
        float fi = i;
        double di = i;
        return s + (long) fi - (long) di;
    }

    static double doubles(double a, double b)
    {
        double r = a * b + 1.0;
        r = r - 2.0;
        r = r / b;
        r = r % a;
        r = -r;
        return r;
    }

    static float floats(float a, float b)
    {
        float r = a * b + 1.0f;
        r = r - 2.0f;
        r = r / b;
        r = r % a;
        r = -r;
        return r;
    }

    static long wide(long n)
    {
        long acc = 0;
        for (long i = 0; i < n; i++)
        {
            acc += (i * 31) ^ (i << 3) ^ (i >>> 2);
            if (i > 1000)
            {
                acc -= i;
            }
        }
        return acc;
    }

    public static void main(String[] args)
    {
        long a = arith(123456789L, -987654321L);
        int c = cmp(42L, 42L) + cmp(-7L, 3L) + cmp(100L, 5L);
        long v = convert(19, 7L, 3.5f, -2.25);
        double dd = doubles(5.0, 4.0);
        float ff = floats(3.0f, 4.0f);
        long ww = wide(2000L);
        System.out.println("longops a=" + a + " c=" + c + " v=" + v +
            " d=" + dd + " f=" + ff + " w=" + ww);
        if (a == 1551921731095325037L && c == 115 && v == 41 &&
            dd == -4.75 && ff == -2.75f && ww == 61446340L)
        {
            System.out.println("longops: ok");
        }
        else
        {
            System.out.println("longops: FAIL");
        }
    }
}
