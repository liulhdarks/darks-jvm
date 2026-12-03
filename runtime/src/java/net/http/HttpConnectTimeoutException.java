package java.net.http;

/**
 * Thrown when the connection to the server cannot be established before the
 * connect timeout expires.
 */
public class HttpConnectTimeoutException extends HttpTimeoutException
{
    private static final long serialVersionUID = 1L;

    public HttpConnectTimeoutException(String message)
    {
        super(message);
    }
}
