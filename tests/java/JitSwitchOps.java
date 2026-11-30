// tableswitch/lookupswitch lower to a native LLVM switch instead of forcing a
// whole-method fallback; a switch inside a loop keeps its back-edge poll so
// safepoints and coroutine yields still fire.  A throw coming out of a
// compiled switch deopts to the in-frame handler or unwinds exactly like the
// interpreter.  Lambdas compile through the invokedynamic single-step
// delegation (lambda metafactory).
public class JitSwitchOps {
    static int dense(int k) {
        switch (k) {          // tableswitch
            case 0: return 10;
            case 1: return 11;
            case 2: return 12;
            case 3: return 13;
            case 4: return 14;
            default: return -1;
        }
    }

    static int sparse(int k) {
        switch (k) {          // lookupswitch
            case -100: return 1;
            case 7: return 2;
            case 1000: return 3;
            case 5000: return 4;
            default: return -1;
        }
    }

    static int loopSwitch(int n) {
        int sum = 0;
        int k = 0;
        for (int i = 0; i < n; i++) {
            switch (k) {      // tableswitch on a loop back edge
                case 0: sum += 1; break;
                case 1: sum += 2; break;
                case 2: sum += 3; break;
                default: sum += 4; break;
            }
            k++;
            if (k == 4) {
                k = 0;
            }
        }
        return sum;
    }

    static int throwSwitch(int k) {
        try {
            switch (k) {
                case 0: throw new IllegalArgumentException("zero");
                case 1: return 100;
                default: return k;
            }
        } catch (IllegalArgumentException e) {
            return -7;
        }
    }

    interface IntFn {
        int apply(int x);
    }

    public static void main(String[] args) {
        int d = dense(3) + dense(9);                       // 13 + -1 = 12
        int s = sparse(7) + sparse(100) + sparse(5000);    // 2 - 1 + 4 = 5
        int l = loopSwitch(10);                            // 10 + 20 = 30
        int t = throwSwitch(0) + throwSwitch(1);           // -7 + 100 = 93
        IntFn fn = x -> x * 3;                             // invokedynamic
        int lam = fn.apply(5);                             // 15
        System.out.println("switch d=" + d + " s=" + s + " l=" + l
                + " t=" + t + " lam=" + lam);
        System.out.println("switch: ok");
    }
}
