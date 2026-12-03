package java.lang.invoke;

import java.lang.reflect.Array;
import java.lang.reflect.Field;

/**
 * Field or array element variable handle.  Access is serialised on the
 * handle instance, which is enough for the atomic access modes the runtime
 * exposes (all threads use the same handle object).
 */
final class VarHandleImpl extends VarHandle
{
    private final Field field;
    private final boolean isStatic;
    private final Class<?> arrayClass;

    VarHandleImpl(Field field, boolean isStatic)
    {
        super(field.getType());
        this.field = field;
        this.isStatic = isStatic;
        this.arrayClass = null;
    }

    VarHandleImpl(Class<?> arrayClass)
    {
        super(arrayClass.getComponentType());
        this.field = null;
        this.isStatic = false;
        this.arrayClass = arrayClass;
    }

    java.util.List<Class<?>> coordinates()
    {
        if (field != null)
        {
            if (isStatic)
            {
                return java.util.Arrays.asList(new Class<?>[0]);
            }
            return java.util.Arrays.asList(new Class<?>[] { field.getDeclaringClass() });
        }
        return java.util.Arrays.asList(new Class<?>[] { arrayClass, int.class });
    }

    Object access(String mode, Object[] args) throws Throwable
    {
        if (mode == null || args == null)
        {
            throw new NullPointerException();
        }
        if (field == null)
        {
            return arrayAccess(mode, args);
        }
        return fieldAccess(mode, args);
    }

    private Object arrayAccess(String mode, Object[] args) throws Throwable
    {
        if (args.length < 2)
        {
            throw new WrongMethodTypeException("array coordinates are (array, index)");
        }
        Object array = args[0];
        int index = ((Number) args[1]).intValue();
        synchronized (this)
        {
            if (isGet(mode))
            {
                return Array.get(array, index);
            }
            if (isSet(mode))
            {
                Array.set(array, index, args[2]);
                return null;
            }
            Object old = Array.get(array, index);
            if (isCompareAndSet(mode))
            {
                if (sameValue(old, args[2]))
                {
                    Array.set(array, index, args[3]);
                    return Boolean.TRUE;
                }
                return Boolean.FALSE;
            }
            if (isCompareAndExchange(mode))
            {
                if (sameValue(old, args[2]))
                {
                    Array.set(array, index, args[3]);
                }
                return old;
            }
            if (mode.startsWith("getAndSet"))
            {
                Array.set(array, index, args[2]);
                return old;
            }
            if (mode.startsWith("getAndAdd"))
            {
                long value = ((Number) old).longValue()
                    + ((Number) args[2]).longValue();
                Object boxed = boxValue(value);
                Array.set(array, index, boxed);
                return old;
            }
            if (mode.startsWith("getAndBitwise"))
            {
                long value = bitwise(mode, ((Number) old).longValue(),
                                     ((Number) args[2]).longValue());
                Array.set(array, index, boxValue(value));
                return old;
            }
        }
        throw new UnsupportedOperationException("access mode " + mode);
    }

    private Object fieldAccess(String mode, Object[] args) throws Throwable
    {
        int coordinate = isStatic ? 0 : 1;
        Object target = isStatic ? null : args[0];
        synchronized (this)
        {
            if (isGet(mode))
            {
                return field.get(target);
            }
            if (isSet(mode))
            {
                field.set(target, args[coordinate]);
                return null;
            }
            Object old = field.get(target);
            if (isCompareAndSet(mode))
            {
                if (sameValue(old, args[coordinate]))
                {
                    field.set(target, args[coordinate + 1]);
                    return Boolean.TRUE;
                }
                return Boolean.FALSE;
            }
            if (isCompareAndExchange(mode))
            {
                if (sameValue(old, args[coordinate]))
                {
                    field.set(target, args[coordinate + 1]);
                }
                return old;
            }
            if (mode.startsWith("getAndSet"))
            {
                field.set(target, args[coordinate]);
                return old;
            }
            if (mode.startsWith("getAndAdd"))
            {
                long value = ((Number) old).longValue()
                    + ((Number) args[coordinate]).longValue();
                field.set(target, boxValue(value));
                return old;
            }
            if (mode.startsWith("getAndBitwise"))
            {
                long value = bitwise(mode, ((Number) old).longValue(),
                                     ((Number) args[coordinate]).longValue());
                field.set(target, boxValue(value));
                return old;
            }
        }
        throw new UnsupportedOperationException("access mode " + mode);
    }

    private static boolean isGet(String mode)
    {
        return "get".equals(mode) || "getVolatile".equals(mode)
            || "getOpaque".equals(mode) || "getAcquire".equals(mode);
    }

    private static boolean isSet(String mode)
    {
        return "set".equals(mode) || "setVolatile".equals(mode)
            || "setOpaque".equals(mode) || "setRelease".equals(mode);
    }

    private static boolean isCompareAndSet(String mode)
    {
        return "compareAndSet".equals(mode) || "weakCompareAndSet".equals(mode)
            || "weakCompareAndSetPlain".equals(mode)
            || "weakCompareAndSetAcquire".equals(mode)
            || "weakCompareAndSetRelease".equals(mode);
    }

    private static boolean isCompareAndExchange(String mode)
    {
        return "compareAndExchange".equals(mode)
            || "compareAndExchangeAcquire".equals(mode)
            || "compareAndExchangeRelease".equals(mode);
    }

    private static long bitwise(String mode, long old, long operand)
    {
        if (mode.startsWith("getAndBitwiseOr"))
        {
            return old | operand;
        }
        if (mode.startsWith("getAndBitwiseAnd"))
        {
            return old & operand;
        }
        return old ^ operand;
    }

    private boolean sameValue(Object a, Object b)
    {
        if (a == null || b == null)
        {
            return a == b;
        }
        if (a instanceof Number && b instanceof Number && varType.isPrimitive())
        {
            if (varType == float.class || varType == double.class)
            {
                return ((Number) a).doubleValue() == ((Number) b).doubleValue();
            }
            return ((Number) a).longValue() == ((Number) b).longValue();
        }
        return a.equals(b);
    }

    private Object boxValue(long value)
    {
        if (varType == int.class)
        {
            return Integer.valueOf((int) value);
        }
        if (varType == long.class)
        {
            return Long.valueOf(value);
        }
        if (varType == short.class)
        {
            return Short.valueOf((short) value);
        }
        if (varType == byte.class)
        {
            return Byte.valueOf((byte) value);
        }
        if (varType == char.class)
        {
            return Character.valueOf((char) value);
        }
        if (varType == float.class)
        {
            return Float.valueOf((float) value);
        }
        if (varType == double.class)
        {
            return Double.valueOf((double) value);
        }
        return Long.valueOf(value);
    }

    public String toString()
    {
        if (field != null)
        {
            return "VarHandle[" + (isStatic ? "static " : "")
                + field.getDeclaringClass().getName() + "." + field.getName() + "]";
        }
        return "VarHandle[" + arrayClass.getName() + " element]";
    }
}
