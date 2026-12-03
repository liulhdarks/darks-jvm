package java.lang.management;

// Bridge to the scheduler's diagnostic snapshot.  Native rows are decoded here
// so the VM side only has to read scheduler state, not construct Java objects.
final class ThreadDiagnostics
{
    private static final char FIELD = '\u0001';
    private static final char FRAME_FIELD = '\u0002';
    private static final char FRAME = '\u0003';

    private ThreadDiagnostics()
    {
    }

    static native int liveThreadCount();

    static native int peakThreadCount();

    static native long startedThreadCount();

    // One packed row per live coroutine.  withFrames also walks parked Java
    // stacks; running threads never contribute frames.
    static native String[] takeSnapshot(boolean withFrames);

    static native long[] deadlockedThreads();

    // Requests the SIGQUIT-style dump (scheduler writes it to stderr at its
    // next idle point).
    static native void requestThreadDump();

    // maxDepth: 0 omits stack traces, a positive value truncates, any negative
    // value requests the complete stack.
    static ThreadInfo[] snapshot(int maxDepth)
    {
        String[] rows = takeSnapshot(maxDepth != 0);
        if (rows == null)
        {
            return new ThreadInfo[0];
        }
        long[] ids = new long[rows.length];
        String[] names = new String[rows.length];
        for (int i = 0; i < rows.length; i++)
        {
            ids[i] = parseLong(field(rows[i], 0));
            names[i] = field(rows[i], 1);
        }
        ThreadInfo[] infos = new ThreadInfo[rows.length];
        for (int i = 0; i < rows.length; i++)
        {
            String row = rows[i];
            int stateCode = parseInt(field(row, 2));
            boolean daemon = "1".equals(field(row, 3));
            boolean inNative = "1".equals(field(row, 4));
            int kind = parseInt(field(row, 5));
            String lock = field(row, 6);
            long ownerId = parseLong(field(row, 7));
            String ownerName = null;
            if (ownerId >= 0)
            {
                for (int k = 0; k < ids.length; k++)
                {
                    if (ids[k] == ownerId)
                    {
                        ownerName = names[k];
                        break;
                    }
                }
            }
            StackTraceElement[] stack = parseFrames(field(row, 9), maxDepth);
            infos[i] = new ThreadInfo(ids[i], names[i], stateOf(stateCode),
                lock.length() == 0 ? null : lock, ownerId, ownerName, stack,
                daemon, inNative, kind == 2);
        }
        return infos;
    }

    private static String field(String row, int index)
    {
        int start = 0;
        for (int i = 0; i < index; i++)
        {
            start = row.indexOf(FIELD, start);
            if (start < 0)
            {
                return "";
            }
            start++;
        }
        int end = row.indexOf(FIELD, start);
        return end < 0 ? row.substring(start) : row.substring(start, end);
    }

    private static String frameField(String frame, int index)
    {
        int start = 0;
        for (int i = 0; i < index; i++)
        {
            start = frame.indexOf(FRAME_FIELD, start);
            if (start < 0)
            {
                return "";
            }
            start++;
        }
        int end = frame.indexOf(FRAME_FIELD, start);
        return end < 0 ? frame.substring(start) : frame.substring(start, end);
    }

    private static StackTraceElement[] parseFrames(String text, int maxDepth)
    {
        if (text.length() == 0)
        {
            return new StackTraceElement[0];
        }
        int count = 0;
        int pos = 0;
        while (pos <= text.length())
        {
            int end = text.indexOf(FRAME, pos);
            count++;
            if (end < 0)
            {
                break;
            }
            pos = end + 1;
        }
        if (maxDepth > 0 && count > maxDepth)
        {
            count = maxDepth;
        }
        StackTraceElement[] frames = new StackTraceElement[count];
        pos = 0;
        for (int i = 0; i < count; i++)
        {
            int end = text.indexOf(FRAME, pos);
            String frame = end < 0 ? text.substring(pos) : text.substring(pos, end);
            pos = end < 0 ? text.length() : end + 1;
            String file = frameField(frame, 2);
            frames[i] = new StackTraceElement(frameField(frame, 0),
                frameField(frame, 1), file.length() == 0 ? null : file,
                parseInt(frameField(frame, 3)));
        }
        return frames;
    }

    private static Thread.State stateOf(int code)
    {
        switch (code)
        {
        case 0:
            return Thread.State.NEW;
        case 2:
            return Thread.State.BLOCKED;
        case 3:
            return Thread.State.WAITING;
        case 4:
            return Thread.State.TIMED_WAITING;
        case 5:
            return Thread.State.TERMINATED;
        default:
            return Thread.State.RUNNABLE;
        }
    }

    private static int parseInt(String text)
    {
        if (text.length() == 0)
        {
            return 0;
        }
        boolean negative = text.charAt(0) == '-';
        int pos = negative ? 1 : 0;
        int value = 0;
        while (pos < text.length())
        {
            value = value * 10 + (text.charAt(pos) - '0');
            pos++;
        }
        return negative ? -value : value;
    }

    private static long parseLong(String text)
    {
        if (text.length() == 0)
        {
            return 0L;
        }
        boolean negative = text.charAt(0) == '-';
        int pos = negative ? 1 : 0;
        long value = 0L;
        while (pos < text.length())
        {
            value = value * 10L + (long)(text.charAt(pos) - '0');
            pos++;
        }
        return negative ? -value : value;
    }
}
