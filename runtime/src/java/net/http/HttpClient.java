package java.net.http;

/**
 * An HTTP client.  The runtime implementation speaks plaintext HTTP/1.1 over
 * {@link java.net.Socket}.
 */
public abstract class HttpClient
{
    protected HttpClient()
    {
    }

    public static HttpClient newHttpClient()
    {
        return new HttpClientImpl(-1L, Redirect.NEVER);
    }

    public static Builder newBuilder()
    {
        return new HttpClientImpl.BuilderImpl();
    }

    public abstract java.util.Optional<java.time.Duration> connectTimeout();

    public abstract Redirect followRedirects();

    public abstract Version version();

    public abstract boolean isShutdown();

    public abstract void shutdown();

    public abstract boolean awaitTermination(java.time.Duration duration);

    public abstract void close();

    public abstract <T> HttpResponse<T> send(
        HttpRequest request, HttpResponse.BodyHandler<T> responseBodyHandler)
        throws java.io.IOException, InterruptedException;

    public abstract <T> java.util.concurrent.CompletableFuture<HttpResponse<T>>
        sendAsync(HttpRequest request,
                  HttpResponse.BodyHandler<T> responseBodyHandler);

    public interface Builder
    {
        Builder version(Version version);

        Builder followRedirects(Redirect policy);

        Builder connectTimeout(java.time.Duration duration);

        Builder executor(java.util.concurrent.Executor executor);

        HttpClient build();
    }

    public enum Version
    {
        HTTP_1_1,
        HTTP_2
    }

    public enum Redirect
    {
        NEVER,
        ALWAYS,
        NORMAL
    }
}
