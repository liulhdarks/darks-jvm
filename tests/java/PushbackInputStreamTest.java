import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.PushbackInputStream;

// Spring wraps request bodies in a PushbackInputStream to peek at the first
// byte before letting the message converters read it; the actuator operation
// handlers take an optional body map, so every actuator request needs this.
public class PushbackInputStreamTest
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

    public static void main(String[] args) throws Exception
    {
        PushbackInputStream in = new PushbackInputStream(
            new ByteArrayInputStream(new byte[] { 1, 2, 3 }));
        check("first", in.read() == 1);
        in.unread(9);
        check("unread byte", in.read() == 9);
        check("next", in.read() == 2);
        check("last", in.read() == 3);
        check("eof", in.read() == -1);

        in = new PushbackInputStream(new ByteArrayInputStream(new byte[] { 5 }));
        in.unread(7);
        boolean full = false;
        try
        {
            in.unread(8);
        }
        catch (IOException e)
        {
            full = true;
        }
        check("buffer full", full);
        check("buffered first", in.read() == 7);
        check("underlying after", in.read() == 5);
        check("eof after", in.read() == -1);

        in = new PushbackInputStream(
            new ByteArrayInputStream(new byte[] { 10, 11 }), 4);
        in.unread(new byte[] { 20, 21 });
        byte[] got = new byte[4];
        int read = in.read(got);
        check("array read count", read == 2);
        check("array order", got[0] == 20 && got[1] == 21);
        check("underlying kept", in.read() == 10 && in.read() == 11);

        in = new PushbackInputStream(
            new ByteArrayInputStream(new byte[] { 1, 2, 3 }), 2);
        in.unread(new byte[] { 8, 9 });
        check("available", in.available() == 5);
        check("skip buffered", in.skip(1) == 1);
        check("skip buffered twice", in.skip(1) == 1);
        check("skip underlying", in.skip(1) == 1);
        check("after skip", in.read() == 2);

        in = new PushbackInputStream(new ByteArrayInputStream(new byte[] { 1 }));
        boolean tooMuch = false;
        try
        {
            in.unread(new byte[] { 1, 2 }, 0, 2);
        }
        catch (IOException e)
        {
            tooMuch = true;
        }
        check("array overflow", tooMuch);
        check("mark unsupported", !in.markSupported());
        boolean reset = false;
        try
        {
            in.reset();
        }
        catch (IOException e)
        {
            reset = true;
        }
        check("reset rejected", reset);
        check("zero length read", in.read(new byte[1], 0, 0) == 0);

        System.out.println("pushback checks=" + checks + " failures=" + failures);
        if (failures == 0)
        {
            System.out.println("pushback: ok");
        }
    }
}
