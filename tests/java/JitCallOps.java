// Call-path workload for the LLVM tier.  Every method here stays inside the
// supported subset (integer/control-flow instructions plus invokes), so the
// class exercises invokestatic, invokespecial, invokevirtual, invokeinterface,
// recursion, a call in a hot loop and an in-frame catch of a throwing callee.
public class JitCallOps
{
    interface Op
    {
        int apply(int a, int b);
    }

    static class Add implements Op
    {
        public int apply(int a, int b)
        {
            return a + b + 1;
        }
    }

    static class Base
    {
        int base(int v)
        {
            return v * 3;
        }

        int call(int v)
        {
            return base(v) + 1;
        }
    }

    static class Derived extends Base
    {
        int base(int v)
        {
            return v * 5;
        }
    }

    static int twice(int v)
    {
        return v + v;
    }

    static int add3(int v)
    {
        return twice(v) + 3;
    }

    static int sumLoop(int n)
    {
        int acc = 0;
        for (int i = 0; i < n; i++)
        {
            acc = add3(acc) + twice(i);
        }
        return acc;
    }

    static int fact(int n)
    {
        if (n <= 1)
        {
            return 1;
        }
        return n * fact(n - 1);
    }

    static int divide(int a, int b)
    {
        return a / b;
    }

    static int guarded(int a, int b)
    {
        try
        {
            return divide(a, b) + 1;
        }
        catch (ArithmeticException expected)
        {
            return -7;
        }
    }

    static int poly(Base target, int v)
    {
        return target.call(v);
    }

    static int iface(Op op, int a, int b)
    {
        return op.apply(a, b);
    }

    public static void main(String[] args)
    {
        int loop = sumLoop(25);
        int d = poly(new Base(), 7);
        int e = poly(new Derived(), 7);
        int f = iface(new Add(), 20, 21);
        int g = fact(10);
        int h = guarded(12, 3);
        int i = guarded(12, 0);
        System.out.println("calls loop=" + loop + " d=" + d + " e=" + e +
                           " f=" + f + " g=" + g + " h=" + h + " i=" + i);
        if (loop == 167772105 && d == 22 && e == 36 && f == 42 && g == 3628800 &&
            h == 5 && i == -7)
        {
            System.out.println("calls: ok");
        }
        else
        {
            System.out.println("calls: FAIL");
        }
    }
}