package java.lang.management;

public class ThreadInfo
{
    private final long threadId;
    private final String threadName;
    private final Thread.State state;
    private final String lockName;
    private final long lockOwnerId;
    private final String lockOwnerName;
    private final StackTraceElement[] stackTrace;
    private final boolean daemon;
    private final boolean inNative;
    private final boolean virtual;

    public ThreadInfo(long threadId, String threadName, Thread.State state)
    {
        this(threadId, threadName, state, null, -1L, null,
             new StackTraceElement[0], false, false, false);
    }

    ThreadInfo(long threadId, String threadName, Thread.State state,
               String lockName, long lockOwnerId, String lockOwnerName,
               StackTraceElement[] stackTrace, boolean daemon,
               boolean inNative, boolean virtual)
    {
        this.threadId = threadId;
        this.threadName = threadName;
        this.state = state;
        this.lockName = lockName;
        this.lockOwnerId = lockOwnerId;
        this.lockOwnerName = lockOwnerName;
        this.stackTrace = stackTrace != null ? stackTrace : new StackTraceElement[0];
        this.daemon = daemon;
        this.inNative = inNative;
        this.virtual = virtual;
    }

    public long getThreadId()
    {
        return threadId;
    }

    public String getThreadName()
    {
        return threadName;
    }

    public Thread.State getThreadState()
    {
        return state;
    }

    public String getLockName()
    {
        return lockName;
    }

    public long getLockOwnerId()
    {
        return lockOwnerId;
    }

    public String getLockOwnerName()
    {
        return lockOwnerName;
    }

    public StackTraceElement[] getStackTrace()
    {
        return stackTrace;
    }

    public boolean isDaemon()
    {
        return daemon;
    }

    public boolean isInNative()
    {
        return inNative;
    }

    public boolean isVirtual()
    {
        return virtual;
    }

    public String toString()
    {
        StringBuilder out = new StringBuilder();
        out.append("ThreadInfo[").append(threadName).append(',').append(state);
        if (lockName != null)
        {
            out.append(",lock=").append(lockName);
            if (lockOwnerName != null)
            {
                out.append(",owner=").append(lockOwnerName);
            }
        }
        out.append(']');
        return out.toString();
    }
}
