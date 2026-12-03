package java.lang.invoke;

/**
 * An immutable description of a method's return and parameter types.
 */
public final class MethodType
{
    private final Class<?> returnType;
    private final Class<?>[] parameterTypes;

    private MethodType(Class<?> returnType, Class<?>[] parameterTypes)
    {
        this.returnType = returnType;
        this.parameterTypes = parameterTypes;
    }

    public static MethodType methodType(Class<?> returnType, Class<?>... parameterTypes)
    {
        if (returnType == null)
        {
            throw new NullPointerException("returnType");
        }
        if (parameterTypes == null)
        {
            parameterTypes = new Class<?>[0];
        }
        Class<?>[] copy = new Class<?>[parameterTypes.length];
        for (int i = 0; i < parameterTypes.length; i++)
        {
            if (parameterTypes[i] == null)
            {
                throw new NullPointerException("parameterTypes[" + i + "]");
            }
            copy[i] = parameterTypes[i];
        }
        return new MethodType(returnType, copy);
    }

    public static MethodType methodType(Class<?> returnType)
    {
        return methodType(returnType, new Class<?>[0]);
    }

    public static MethodType methodType(Class<?> returnType,
                                        java.util.List<Class<?>> parameterTypes)
    {
        if (parameterTypes == null)
        {
            return methodType(returnType);
        }
        Class<?>[] array = new Class<?>[parameterTypes.size()];
        for (int i = 0; i < array.length; i++)
        {
            array[i] = parameterTypes.get(i);
        }
        return methodType(returnType, array);
    }

    public Class<?> returnType()
    {
        return returnType;
    }

    public int parameterCount()
    {
        return parameterTypes.length;
    }

    public Class<?> parameterType(int index)
    {
        return parameterTypes[index];
    }

    public Class<?>[] parameterArray()
    {
        Class<?>[] copy = new Class<?>[parameterTypes.length];
        System.arraycopy(parameterTypes, 0, copy, 0, parameterTypes.length);
        return copy;
    }

    public java.util.List<Class<?>> parameterList()
    {
        return java.util.Arrays.asList(parameterArray());
    }

    public MethodType changeReturnType(Class<?> newReturnType)
    {
        return methodType(newReturnType, parameterArray());
    }

    public MethodType changeParameterType(int index, Class<?> newType)
    {
        Class<?>[] copy = parameterArray();
        copy[index] = newType;
        return methodType(returnType, copy);
    }

    public MethodType appendParameterTypes(Class<?>... types)
    {
        Class<?>[] copy = new Class<?>[parameterTypes.length + types.length];
        System.arraycopy(parameterTypes, 0, copy, 0, parameterTypes.length);
        System.arraycopy(types, 0, copy, parameterTypes.length, types.length);
        return methodType(returnType, copy);
    }

    public MethodType dropParameterTypes(int from, int to)
    {
        if (from < 0 || to > parameterTypes.length || from > to)
        {
            throw new IndexOutOfBoundsException();
        }
        Class<?>[] copy = new Class<?>[parameterTypes.length - (to - from)];
        System.arraycopy(parameterTypes, 0, copy, 0, from);
        System.arraycopy(parameterTypes, to, copy, from,
                         parameterTypes.length - to);
        return methodType(returnType, copy);
    }

    public MethodType generic()
    {
        return this;
    }

    public MethodType wrap()
    {
        return this;
    }

    public MethodType unwrap()
    {
        return this;
    }

    public boolean equals(Object other)
    {
        if (this == other)
        {
            return true;
        }
        if (!(other instanceof MethodType))
        {
            return false;
        }
        MethodType type = (MethodType) other;
        if (returnType != type.returnType ||
            parameterTypes.length != type.parameterTypes.length)
        {
            return false;
        }
        for (int i = 0; i < parameterTypes.length; i++)
        {
            if (parameterTypes[i] != type.parameterTypes[i])
            {
                return false;
            }
        }
        return true;
    }

    public int hashCode()
    {
        int hash = returnType.hashCode();
        for (int i = 0; i < parameterTypes.length; i++)
        {
            hash = hash * 31 + parameterTypes[i].hashCode();
        }
        return hash;
    }

    public String toString()
    {
        StringBuilder builder = new StringBuilder("(");
        for (int i = 0; i < parameterTypes.length; i++)
        {
            if (i > 0)
            {
                builder.append(',');
            }
            builder.append(parameterTypes[i].getName());
        }
        builder.append(')');
        builder.append(returnType.getName());
        return builder.toString();
    }
}
