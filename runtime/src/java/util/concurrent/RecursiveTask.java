package java.util.concurrent;

/**
 * A {@link ForkJoinTask} that returns a result from {@link #compute()}.
 */
public abstract class RecursiveTask<V> extends ForkJoinTask<V>
{
    V result;

    protected abstract V compute();

    protected final boolean exec()
    {
        result = compute();
        return true;
    }

    public final V getRawResult()
    {
        return result;
    }

    protected final void setRawResult(V value)
    {
        result = value;
    }
}
