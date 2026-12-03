package java.net.http;

/**
 * An HTTP response.  The body type is determined by the {@link BodyHandler}
 * passed to {@code HttpClient.send}.
 */
public interface HttpResponse<T>
{
    int statusCode();

    HttpRequest request();

    HttpHeaders headers();

    T body();

    java.net.URI uri();

    HttpClient.Version version();

    interface BodyHandler<T>
    {
        BodySubscriber<T> apply(ResponseInfo responseInfo);
    }

    interface BodySubscriber<T>
        extends java.util.concurrent.Flow.Subscriber<java.util.List<java.nio.ByteBuffer>>
    {
        java.util.concurrent.CompletionStage<T> getBody();
    }

    interface ResponseInfo
    {
        int statusCode();

        HttpHeaders headers();

        HttpRequest request();

        java.util.Optional<HttpResponse<?>> previousResponse();
    }
}
