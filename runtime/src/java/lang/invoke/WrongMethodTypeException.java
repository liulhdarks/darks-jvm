package java.lang.invoke;

/**
 * Thrown when a method handle is invoked with a type that does not match the
 * handle's method type.
 */
public class WrongMethodTypeException extends RuntimeException
{
    public WrongMethodTypeException()
    {
    }

    public WrongMethodTypeException(String message)
    {
        super(message);
    }
}
