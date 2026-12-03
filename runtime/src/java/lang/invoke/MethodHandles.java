package java.lang.invoke;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

/**
 * Factory methods and the capability-based {@link Lookup} used to create
 * method handles and variable handles.  Handles are reflection backed, so
 * access checks are those of {@code java.lang.reflect}.
 */
public final class MethodHandles
{
    private MethodHandles()
    {
    }

    public static Lookup lookup()
    {
        return new Lookup(Object.class, Lookup.ALL_MODES);
    }

    public static Lookup publicLookup()
    {
        return new Lookup(Object.class, Lookup.PUBLIC);
    }

    public static Lookup privateLookupIn(Class<?> targetClass, Lookup lookup)
    {
        if (targetClass == null || lookup == null)
        {
            throw new NullPointerException();
        }
        return new Lookup(targetClass, Lookup.ALL_MODES);
    }

    public static VarHandle arrayElementVarHandle(Class<?> arrayClass)
    {
        if (arrayClass == null)
        {
            throw new NullPointerException("arrayClass");
        }
        if (!arrayClass.isArray())
        {
            throw new IllegalArgumentException("not an array class: " + arrayClass.getName());
        }
        return new VarHandleImpl(arrayClass);
    }

    public static final class Lookup
    {
        static final int PUBLIC = 1;
        static final int ALL_MODES = 15;

        private final Class<?> lookupClass;
        private final int modes;

        Lookup(Class<?> lookupClass, int modes)
        {
            this.lookupClass = lookupClass;
            this.modes = modes;
        }

        public Class<?> lookupClass()
        {
            return lookupClass;
        }

        public int lookupModes()
        {
            return modes;
        }

        public Lookup in(Class<?> requestedLookupClass)
        {
            if (requestedLookupClass == null)
            {
                throw new NullPointerException("requestedLookupClass");
            }
            return new Lookup(requestedLookupClass, modes);
        }

        public Class<?> findClass(String targetName) throws ClassNotFoundException
        {
            if (targetName == null)
            {
                throw new NullPointerException("targetName");
            }
            return Class.forName(targetName, false, lookupClass.getClassLoader());
        }

        public MethodHandle findStatic(Class<?> refc, String name, MethodType type)
            throws NoSuchMethodException, IllegalAccessException
        {
            Method method = refc.getDeclaredMethod(name, type.parameterArray());
            method.setAccessible(true);
            return new MethodHandleImpl(type, MethodHandleImpl.STATIC, method,
                                        null, null, null);
        }

        public MethodHandle findVirtual(Class<?> refc, String name, MethodType type)
            throws NoSuchMethodException, IllegalAccessException
        {
            Method method = refc.getDeclaredMethod(name,
                                                   dropReceiver(type));
            method.setAccessible(true);
            return new MethodHandleImpl(type, MethodHandleImpl.VIRTUAL, method,
                                        null, null, null);
        }

        public MethodHandle findSpecial(Class<?> refc, String name, MethodType type,
                                        Class<?> specialCaller)
            throws NoSuchMethodException, IllegalAccessException
        {
            Method method = refc.getDeclaredMethod(name,
                                                   dropReceiver(type));
            method.setAccessible(true);
            return new MethodHandleImpl(type, MethodHandleImpl.VIRTUAL, method,
                                        null, null, null);
        }

        public MethodHandle findConstructor(Class<?> refc, MethodType type)
            throws NoSuchMethodException, IllegalAccessException
        {
            Constructor<?> constructor =
                refc.getDeclaredConstructor(type.parameterArray());
            constructor.setAccessible(true);
            return new MethodHandleImpl(type, MethodHandleImpl.CONSTRUCTOR, null,
                                        constructor, null, null);
        }

        public MethodHandle findGetter(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            MethodType handleType = MethodType.methodType(type, refc);
            return new MethodHandleImpl(handleType, MethodHandleImpl.FIELD_GET,
                                        null, null, field, null);
        }

        public MethodHandle findSetter(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            MethodType handleType = MethodType.methodType(void.class, refc, type);
            return new MethodHandleImpl(handleType, MethodHandleImpl.FIELD_SET,
                                        null, null, field, null);
        }

        public MethodHandle findStaticGetter(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            MethodType handleType = MethodType.methodType(type);
            return new MethodHandleImpl(handleType, MethodHandleImpl.STATIC_FIELD_GET,
                                        null, null, field, null);
        }

        public MethodHandle findStaticSetter(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            MethodType handleType = MethodType.methodType(void.class, type);
            return new MethodHandleImpl(handleType, MethodHandleImpl.STATIC_FIELD_SET,
                                        null, null, field, null);
        }

        public MethodHandle unreflect(Method method) throws IllegalAccessException
        {
            if (method == null)
            {
                throw new NullPointerException("method");
            }
            method.setAccessible(true);
            MethodType type = methodTypeOf(method);
            int kind = java.lang.reflect.Modifier.isStatic(method.getModifiers())
                ? MethodHandleImpl.STATIC : MethodHandleImpl.VIRTUAL;
            return new MethodHandleImpl(type, kind, method, null, null, null);
        }

        public MethodHandle unreflectSpecial(Method method, Class<?> specialCaller)
            throws IllegalAccessException
        {
            return unreflect(method);
        }

        public MethodHandle unreflectConstructor(Constructor<?> constructor)
            throws IllegalAccessException
        {
            if (constructor == null)
            {
                throw new NullPointerException("constructor");
            }
            constructor.setAccessible(true);
            Class<?>[] parameters = constructor.getParameterTypes();
            Class<?>[] handleParameters = new Class<?>[parameters.length];
            System.arraycopy(parameters, 0, handleParameters, 0, parameters.length);
            MethodType type = MethodType.methodType(constructor.getDeclaringClass(),
                                                    handleParameters);
            return new MethodHandleImpl(type, MethodHandleImpl.CONSTRUCTOR, null,
                                        constructor, null, null);
        }

        public MethodHandle unreflectGetter(Field field) throws IllegalAccessException
        {
            if (field == null)
            {
                throw new NullPointerException("field");
            }
            field.setAccessible(true);
            boolean isStatic =
                java.lang.reflect.Modifier.isStatic(field.getModifiers());
            MethodType type = isStatic
                ? MethodType.methodType(field.getType())
                : MethodType.methodType(field.getType(), field.getDeclaringClass());
            return new MethodHandleImpl(type,
                                        isStatic ? MethodHandleImpl.STATIC_FIELD_GET
                                                 : MethodHandleImpl.FIELD_GET,
                                        null, null, field, null);
        }

        public MethodHandle unreflectSetter(Field field) throws IllegalAccessException
        {
            if (field == null)
            {
                throw new NullPointerException("field");
            }
            field.setAccessible(true);
            boolean isStatic =
                java.lang.reflect.Modifier.isStatic(field.getModifiers());
            MethodType type = isStatic
                ? MethodType.methodType(void.class, field.getType())
                : MethodType.methodType(void.class, field.getDeclaringClass(),
                                        field.getType());
            return new MethodHandleImpl(type,
                                        isStatic ? MethodHandleImpl.STATIC_FIELD_SET
                                                 : MethodHandleImpl.FIELD_SET,
                                        null, null, field, null);
        }

        public VarHandle findVarHandle(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            return new VarHandleImpl(field, false);
        }

        public VarHandle findStaticVarHandle(Class<?> refc, String name, Class<?> type)
            throws NoSuchFieldException, IllegalAccessException
        {
            Field field = refc.getDeclaredField(name);
            field.setAccessible(true);
            return new VarHandleImpl(field, true);
        }

        public String toString()
        {
            return "Lookup[" + lookupClass.getName() + "]";
        }

        private static Class<?>[] dropReceiver(MethodType type)
        {
            if (type.parameterCount() == 0)
            {
                return new Class<?>[0];
            }
            return type.dropParameterTypes(0, 1).parameterArray();
        }

        private static MethodType methodTypeOf(Method method)
        {
            Class<?>[] parameters = method.getParameterTypes();
            Class<?>[] handleParameters;
            boolean isStatic =
                java.lang.reflect.Modifier.isStatic(method.getModifiers());
            if (isStatic)
            {
                handleParameters = new Class<?>[parameters.length];
                System.arraycopy(parameters, 0, handleParameters, 0, parameters.length);
            }
            else
            {
                handleParameters = new Class<?>[parameters.length + 1];
                handleParameters[0] = method.getDeclaringClass();
                System.arraycopy(parameters, 0, handleParameters, 1, parameters.length);
            }
            return MethodType.methodType(method.getReturnType(), handleParameters);
        }
    }
}
