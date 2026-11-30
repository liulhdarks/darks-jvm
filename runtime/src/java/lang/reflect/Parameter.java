package java.lang.reflect;

import java.lang.annotation.Annotation;

public final class Parameter implements AnnotatedElement
{
    private final Executable executable;
    private final Class type;
    private final int index;

    Parameter(Executable executable, Class type, int index)
    {
        this.executable = executable;
        this.type = type;
        this.index = index;
    }

    public String getName()
    {
        return "arg" + index;
    }

    public int getModifiers()
    {
        return 0;
    }

    public boolean isNamePresent()
    {
        return false;
    }

    public Executable getDeclaringExecutable()
    {
        return executable;
    }

    public int getIndex()
    {
        return index;
    }

    public Class getType()
    {
        return type;
    }

    public Type getParameterizedType()
    {
        return type;
    }

    public AnnotatedType getAnnotatedType()
    {
        return AnnotatedTypeImpl.of(type);
    }

    public boolean isImplicit()
    {
        return false;
    }

    public boolean isSynthetic()
    {
        return false;
    }

    public boolean isVarArgs()
    {
        return executable != null && executable.isVarArgs()
            && index == executable.getParameterCount() - 1;
    }

    private Annotation[] declaredAnnotations()
    {
        if (executable == null)
        {
            return new Annotation[0];
        }
        Annotation[][] all = executable.getParameterAnnotations();
        if (all == null || index < 0 || index >= all.length || all[index] == null)
        {
            return new Annotation[0];
        }
        return all[index];
    }

    public <T extends Annotation> T getAnnotation(Class<T> annotationClass)
    {
        Annotation[] all = declaredAnnotations();
        for (int i = 0; i < all.length; i++)
        {
            if (all[i].annotationType() == annotationClass)
            {
                return (T)all[i];
            }
        }
        return null;
    }

    public <T extends Annotation> T[] getAnnotationsByType(Class<T> annotationClass)
    {
        return getDeclaredAnnotationsByType(annotationClass);
    }

    public Annotation[] getAnnotations()
    {
        return declaredAnnotations();
    }

    public <T extends Annotation> T getDeclaredAnnotation(Class<T> annotationClass)
    {
        return getAnnotation(annotationClass);
    }

    public <T extends Annotation> T[] getDeclaredAnnotationsByType(Class<T> annotationClass)
    {
        Annotation[] all = declaredAnnotations();
        int count = 0;
        for (int i = 0; i < all.length; i++)
        {
            if (all[i].annotationType() == annotationClass)
            {
                count++;
            }
        }
        T[] result = (T[])Array.newInstance(annotationClass, count);
        int at = 0;
        for (int i = 0; i < all.length; i++)
        {
            if (all[i].annotationType() == annotationClass)
            {
                result[at++] = (T)all[i];
            }
        }
        return result;
    }

    public Annotation[] getDeclaredAnnotations()
    {
        return declaredAnnotations();
    }

    public boolean isAnnotationPresent(Class<? extends Annotation> annotationClass)
    {
        return getAnnotation(annotationClass) != null;
    }

    public String toString()
    {
        return type == null ? "null" : type.getName();
    }
}
