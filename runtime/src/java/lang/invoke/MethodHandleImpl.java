package java.lang.invoke;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/**
 * Reflection-backed method handle.  The VM does not need a separate
 * bytecode-level implementation: argument adaptation and primitive boxing
 * happen in the reflective invoke path.
 */
final class MethodHandleImpl extends MethodHandle
{
    static final int STATIC = 1;
    static final int VIRTUAL = 2;
    static final int CONSTRUCTOR = 3;
    static final int FIELD_GET = 4;
    static final int FIELD_SET = 5;
    static final int STATIC_FIELD_GET = 6;
    static final int STATIC_FIELD_SET = 7;

    private final int kind;
    private final Method method;
    private final Constructor<?> constructor;
    private final Field field;
    private final Object boundReceiver;

    MethodHandleImpl(MethodType type, int kind, Method method,
                     Constructor<?> constructor, Field field,
                     Object boundReceiver)
    {
        super(type);
        this.kind = kind;
        this.method = method;
        this.constructor = constructor;
        this.field = field;
        this.boundReceiver = boundReceiver;
    }

    Object invokeWithArgumentsImpl(Object[] arguments) throws Throwable
    {
        if (arguments == null)
        {
            arguments = new Object[0];
        }
        switch (kind)
        {
        case STATIC:
            return invokeReflect(method, null, arguments);
        case VIRTUAL:
            {
                Object receiver = boundReceiver;
                Object[] actual = arguments;
                if (receiver == null)
                {
                    if (arguments.length == 0)
                    {
                        throw new WrongMethodTypeException("receiver is missing");
                    }
                    receiver = arguments[0];
                    actual = new Object[arguments.length - 1];
                    System.arraycopy(arguments, 1, actual, 0, actual.length);
                }
                if (receiver == null)
                {
                    throw new NullPointerException("receiver");
                }
                return invokeReflect(method, receiver, actual);
            }
        case CONSTRUCTOR:
            try
            {
                return constructor.newInstance(arguments);
            }
            catch (InvocationTargetException e)
            {
                throw unwrap(e);
            }
        case FIELD_GET:
            {
                Object receiver = boundReceiver != null
                    ? boundReceiver
                    : (arguments.length > 0 ? arguments[0] : null);
                return field.get(receiver);
            }
        case FIELD_SET:
            {
                Object receiver = boundReceiver;
                Object value;
                if (receiver == null)
                {
                    receiver = arguments.length > 0 ? arguments[0] : null;
                    value = arguments.length > 1 ? arguments[1] : null;
                }
                else
                {
                    value = arguments.length > 0 ? arguments[0] : null;
                }
                field.set(receiver, value);
                return null;
            }
        case STATIC_FIELD_GET:
            return field.get(null);
        case STATIC_FIELD_SET:
            field.set(null, arguments.length > 0 ? arguments[0] : null);
            return null;
        default:
            throw new UnsupportedOperationException("unknown method handle kind");
        }
    }

    public MethodHandle bindTo(Object x)
    {
        MethodType boundType = type().parameterCount() > 0
            ? type().dropParameterTypes(0, 1) : type();
        return new MethodHandleImpl(boundType, kind, method, constructor, field, x);
    }

    private static Object invokeReflect(Method method, Object receiver, Object[] args)
        throws Throwable
    {
        try
        {
            return method.invoke0(receiver, args);
        }
        catch (Throwable t)
        {
            if (t instanceof InvocationTargetException)
            {
                Throwable cause = ((InvocationTargetException) t).getCause();
                throw cause != null ? cause : t;
            }
            throw t;
        }
    }

    private static Throwable unwrap(InvocationTargetException e)
    {
        Throwable cause = e.getCause();
        return cause != null ? cause : e;
    }
}
