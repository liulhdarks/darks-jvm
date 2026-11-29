// Integer-only workload for the LLVM tier. Every method here stays inside the
// supported subset (no allocation, calls, fields or divisions), so the whole
// class exercises machine-code generation, including shifts, truncations and
// nested loops with back-edge safepoint polls.
public class JitIntOps
{
    static int trunc(int v)
    {
        return (byte) v + (char) (v >> 8) + (short) (v << 3);
    }

    static int shifts(int v, int n)
    {
        int r = 0;
        for (int i = 0; i < n; i++)
        {
            r += (v << (i & 31)) ^ (v >>> (i & 15)) ^ (v >> (i & 7));
        }
        return r;
    }

    static int mixed(int n)
    {
        int acc = 0;
        for (int i = 0; i < n; i++)
        {
            if ((i & 3) == 0)
            {
                acc += i * 5;
            }
            else if ((i & 3) == 1)
            {
                acc -= i ^ 7;
            }
            else
            {
                acc += (i << 1) - (i >>> 2);
            }
        }
        return acc;
    }

    static int nested(int n)
    {
        int sum = 0;
        int i = 0;
        while (i < n)
        {
            int j = 0;
            while (j <= i)
            {
                sum += (i * j) ^ (i + j);
                j++;
            }
            i++;
        }
        return sum;
    }

    public static void main(String[] args)
    {
        int a = trunc(0x12345);
        int b = shifts(0x5bd1e995, 37);
        int c = mixed(1000);
        int d = nested(12);
        System.out.println("intops a=" + a + " b=" + b + " c=" + c + " d=" + d);
        if (a == 7056 && b == 1877074044 && c == 935750 && d == 2549)
        {
            System.out.println("intops: ok");
        }
        else
        {
            System.out.println("intops: FAIL");
        }
    }
}