import java.lang.annotation.Annotation;
import java.lang.annotation.ElementType;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.lang.annotation.Target;
import java.lang.reflect.Method;
import java.lang.reflect.Parameter;

// Parameter.getAnnotation backs Spring Boot's @Selector detection (actuator
// path variables such as /actuator/caches/{cacheManager}/{cache}): the data
// comes from the method's RuntimeVisibleParameterAnnotations attribute through
// Executable.getParameterAnnotations(), which used to be parsed but never
// surfaced by Parameter.
public class JdkParameterAnnotationTest
{
    @Retention(RetentionPolicy.RUNTIME)
    @Target(ElementType.PARAMETER)
    public @interface Mark
    {
        String value() default "";
    }

    public static class Sample
    {
        public void two(@Mark("first") String first, String second)
        {
        }

        public void none(String only)
        {
        }
    }

    private static int checks;
    private static int failures;

    private static void check(String name, boolean condition)
    {
        checks++;
        if (!condition)
        {
            failures++;
            System.out.println("FAIL " + name);
        }
    }

    public static void main(String[] args) throws Exception
    {
        Method two = Sample.class.getDeclaredMethod("two", String.class, String.class);
        Parameter[] parameters = two.getParameters();
        check("parameter count", parameters.length == 2);
        Parameter first = parameters[0];
        Parameter second = parameters[1];
        check("first annotation", first.getAnnotation(Mark.class) != null);
        check("first value", "first".equals(first.getAnnotation(Mark.class).value()));
        check("first present", first.isAnnotationPresent(Mark.class));
        check("first declared", first.getDeclaredAnnotation(Mark.class) != null);
        check("first annotations", first.getAnnotations().length == 1);
        check("first declared annotations", first.getDeclaredAnnotations().length == 1);
        check("first by type", first.getAnnotationsByType(Mark.class).length == 1);
        check("second annotation", second.getAnnotation(Mark.class) == null);
        check("second annotations", second.getAnnotations().length == 0);
        check("second present", !second.isAnnotationPresent(Mark.class));
        check("second by type", second.getAnnotationsByType(Mark.class).length == 0);
        check("unknown annotation", first.getAnnotation(Deprecated.class) == null);

        Annotation[][] all = two.getParameterAnnotations();
        check("executable arrays", all.length == 2);
        check("executable first", all[0].length == 1);
        check("executable second", all[1].length == 0);

        Parameter only = Sample.class.getDeclaredMethod("none", String.class)
            .getParameters()[0];
        check("unannotated empty", only.getAnnotations().length == 0);
        check("unannotated null", only.getAnnotation(Mark.class) == null);

        System.out.println("parameter-annotations checks=" + checks
            + " failures=" + failures);
        if (failures == 0)
        {
            System.out.println("parameter annotations: ok");
        }
    }
}
