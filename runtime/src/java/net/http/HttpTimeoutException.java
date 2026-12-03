package java.net.http;

/**
 * Thrown when an HTTP request or response exceeds the configured timeout.
 */
public class HttpTimeoutException extends java.io.IOException
{
    private static final long serialVersionUID = 1L;

    public HttpTimeoutException(String message)
    {
        super(message);
    }
}
