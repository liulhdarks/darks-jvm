package java.lang.invoke;

/**
 * A typed reference to a method, constructor or field.
 *
 * {@code invoke} and {@code invokeExact} are signature-polymorphic: the
 * interpreter routes call sites to {@link #invokePolymorphic}, which is also
 * what {@link #invokeWithArguments} uses.
 */
public abstract class MethodHandle
{
    private final MethodType type;

    MethodHandle(MethodType type)
    {
        if (type == null)
        {
            throw new NullPointerException("type");
        }
        this.type = type;
    }

    public final MethodType type()
    {
        return type;
    }

    public final native Object invokeExact(Object... args) throws Throwable;

    public final native Object invoke(Object... args) throws Throwable;

    public final native Object invokeBasic(Object... args) throws Throwable;

    public final Object invokeWithArguments(Object... arguments) throws Throwable
    {
        Object[] array = arguments == null ? new Object[0] : arguments;
        return invokeWithArgumentsImpl(array);
    }

    public final Object invokeWithArguments(java.util.List<?> arguments) throws Throwable
    {
        Object[] array = arguments == null ? new Object[0] : arguments.toArray();
        return invokeWithArgumentsImpl(array);
    }

    // Entry point for the interpreter's signature-polymorphic call sites.
    public final Object invokePolymorphic(String name, Object[] arguments) throws Throwable
    {
        return invokeWithArgumentsImpl(arguments == null ? new Object[0] : arguments);
    }

    abstract Object invokeWithArgumentsImpl(Object[] arguments) throws Throwable;

    public MethodHandle bindTo(Object x)
    {
        throw new UnsupportedOperationException("bindTo");
    }

    public MethodHandle asType(MethodType newType)
    {
        if (newType == null)
        {
            throw new NullPointerException("newType");
        }
        if (newType.parameterCount() != type.parameterCount())
        {
            throw new WrongMethodTypeException("cannot convert " + type
                                              + " to " + newType);
        }
        return this;
    }

    public MethodHandle asFixedArity()
    {
        return this;
    }

    public boolean isVarargsCollector()
    {
        return false;
    }

    public String toString()
    {
        return getClass().getName() + type;
    }
}
