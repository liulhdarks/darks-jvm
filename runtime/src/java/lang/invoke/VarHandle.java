package java.lang.invoke;

/**
 * A typed reference to a variable (field or array element) with atomic and
 * ordering access modes.  The access methods are signature-polymorphic: the
 * interpreter boxes the call-site arguments and routes them to
 * {@link #accessPolymorphic}.
 */
public abstract class VarHandle
{
    protected final Class<?> varType;

    VarHandle(Class<?> varType)
    {
        if (varType == null)
        {
            throw new NullPointerException("varType");
        }
        this.varType = varType;
    }

    public final Class<?> varType()
    {
        return varType;
    }

    public final java.util.List<Class<?>> coordinateTypes()
    {
        return coordinates();
    }

    abstract java.util.List<Class<?>> coordinates();

    abstract Object access(String mode, Object[] args) throws Throwable;

    // Entry point for the interpreter's signature-polymorphic call sites.
    public final Object accessPolymorphic(String mode, Object[] args) throws Throwable
    {
        return access(mode, args == null ? new Object[0] : args);
    }

    public final boolean hasInvokeExactBehavior()
    {
        return false;
    }

    public final boolean isAccessModeSupported(AccessMode accessMode)
    {
        return accessMode != null;
    }

    public final native Object get(Object... args);

    public final native void set(Object... args);

    public final native Object getVolatile(Object... args);

    public final native void setVolatile(Object... args);

    public final native Object getOpaque(Object... args);

    public final native void setOpaque(Object... args);

    public final native Object getAcquire(Object... args);

    public final native void setRelease(Object... args);

    public final native boolean compareAndSet(Object... args);

    public final native boolean weakCompareAndSet(Object... args);

    public final native boolean weakCompareAndSetPlain(Object... args);

    public final native boolean weakCompareAndSetAcquire(Object... args);

    public final native boolean weakCompareAndSetRelease(Object... args);

    public final native Object compareAndExchange(Object... args);

    public final native Object compareAndExchangeAcquire(Object... args);

    public final native Object compareAndExchangeRelease(Object... args);

    public final native Object getAndSet(Object... args);

    public final native Object getAndSetAcquire(Object... args);

    public final native Object getAndSetRelease(Object... args);

    public final native Object getAndAdd(Object... args);

    public final native Object getAndAddAcquire(Object... args);

    public final native Object getAndAddRelease(Object... args);

    public final native Object getAndBitwiseOr(Object... args);

    public final native Object getAndBitwiseOrAcquire(Object... args);

    public final native Object getAndBitwiseOrRelease(Object... args);

    public final native Object getAndBitwiseAnd(Object... args);

    public final native Object getAndBitwiseAndAcquire(Object... args);

    public final native Object getAndBitwiseAndRelease(Object... args);

    public final native Object getAndBitwiseXor(Object... args);

    public final native Object getAndBitwiseXorAcquire(Object... args);

    public final native Object getAndBitwiseXorRelease(Object... args);

    public enum AccessMode
    {
        GET,
        SET,
        GET_VOLATILE,
        SET_VOLATILE,
        GET_OPAQUE,
        SET_OPAQUE,
        GET_ACQUIRE,
        SET_RELEASE,
        GET_AND_SET,
        GET_AND_SET_ACQUIRE,
        GET_AND_SET_RELEASE,
        COMPARE_AND_SET,
        COMPARE_AND_EXCHANGE,
        COMPARE_AND_EXCHANGE_ACQUIRE,
        COMPARE_AND_EXCHANGE_RELEASE,
        WEAK_COMPARE_AND_SET_PLAIN,
        WEAK_COMPARE_AND_SET,
        WEAK_COMPARE_AND_SET_ACQUIRE,
        WEAK_COMPARE_AND_SET_RELEASE,
        GET_AND_ADD,
        GET_AND_ADD_ACQUIRE,
        GET_AND_ADD_RELEASE,
        GET_AND_BITWISE_OR,
        GET_AND_BITWISE_OR_ACQUIRE,
        GET_AND_BITWISE_OR_RELEASE,
        GET_AND_BITWISE_AND,
        GET_AND_BITWISE_AND_ACQUIRE,
        GET_AND_BITWISE_AND_RELEASE,
        GET_AND_BITWISE_XOR,
        GET_AND_BITWISE_XOR_ACQUIRE,
        GET_AND_BITWISE_XOR_RELEASE
    }
}
