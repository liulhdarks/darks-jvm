package java.net.http;

/**
 * Factory methods for response body handlers.  Response bodies are buffered
 * in full before being delivered to the subscriber.
 */
public final class BodyHandlers
{
    private BodyHandlers()
    {
    }

    public static HttpResponse.BodyHandler<String> ofString()
    {
        return ofString(java.nio.charset.StandardCharsets.UTF_8);
    }

    public static HttpResponse.BodyHandler<String> ofString(
        final java.nio.charset.Charset charset)
    {
        if (charset == null)
        {
            throw new NullPointerException("charset");
        }
        return new HttpResponse.BodyHandler<String>() {
            public HttpResponse.BodySubscriber<String> apply(
                HttpResponse.ResponseInfo responseInfo)
            {
                return new CollectingSubscriber<String>() {
                    String convert(byte[] body)
                    {
                        return new String(body, charset);
                    }
                };
            }
        };
    }

    public static HttpResponse.BodyHandler<byte[]> ofByteArray()
    {
        return new HttpResponse.BodyHandler<byte[]>() {
            public HttpResponse.BodySubscriber<byte[]> apply(
                HttpResponse.ResponseInfo responseInfo)
            {
                return new CollectingSubscriber<byte[]>() {
                    byte[] convert(byte[] body)
                    {
                        return body;
                    }
                };
            }
        };
    }

    public static HttpResponse.BodyHandler<Void> discarding()
    {
        return new HttpResponse.BodyHandler<Void>() {
            public HttpResponse.BodySubscriber<Void> apply(
                HttpResponse.ResponseInfo responseInfo)
            {
                return new CollectingSubscriber<Void>() {
                    Void convert(byte[] body)
                    {
                        return null;
                    }
                };
            }
        };
    }

    private abstract static class CollectingSubscriber<T>
        implements HttpResponse.BodySubscriber<T>
    {
        private final java.io.ByteArrayOutputStream buffer =
            new java.io.ByteArrayOutputStream();
        private final java.util.concurrent.CompletableFuture<T> result =
            new java.util.concurrent.CompletableFuture<T>();

        abstract T convert(byte[] body);

        public void onSubscribe(java.util.concurrent.Flow.Subscription subscription)
        {
            if (subscription == null)
            {
                throw new NullPointerException("subscription");
            }
        }

        public void onNext(java.util.List<java.nio.ByteBuffer> chunks)
        {
            if (chunks == null)
            {
                return;
            }
            for (java.nio.ByteBuffer chunk : chunks)
            {
                if (chunk == null)
                {
                    continue;
                }
                byte[] bytes = new byte[chunk.remaining()];
                chunk.get(bytes);
                buffer.write(bytes, 0, bytes.length);
            }
        }

        public void onError(Throwable throwable)
        {
            result.completeExceptionally(throwable);
        }

        public void onComplete()
        {
            result.complete(convert(buffer.toByteArray()));
        }

        public java.util.concurrent.CompletionStage<T> getBody()
        {
            return result;
        }
    }
}
