package java.net.http;

/**
 * Factory methods for request body publishers.  The plaintext HTTP/1.1
 * client buffers the request body, so every publisher exposes the bytes it
 * will send.
 */
public final class BodyPublishers
{
    private BodyPublishers()
    {
    }

    public static HttpRequest.BodyPublisher ofString(String body)
    {
        return ofString(body, java.nio.charset.StandardCharsets.UTF_8);
    }

    public static HttpRequest.BodyPublisher ofString(String body,
                                                    java.nio.charset.Charset charset)
    {
        if (body == null)
        {
            throw new NullPointerException("body");
        }
        if (charset == null)
        {
            throw new NullPointerException("charset");
        }
        return new BytesPublisher(body.getBytes(charset));
    }

    public static HttpRequest.BodyPublisher ofByteArray(byte[] body)
    {
        if (body == null)
        {
            throw new NullPointerException("body");
        }
        byte[] copy = new byte[body.length];
        System.arraycopy(body, 0, copy, 0, body.length);
        return new BytesPublisher(copy);
    }

    public static HttpRequest.BodyPublisher noBody()
    {
        return new BytesPublisher(new byte[0]);
    }

    static final class BytesPublisher implements HttpRequest.BodyPublisher
    {
        private final byte[] bytes;

        BytesPublisher(byte[] bytes)
        {
            this.bytes = bytes;
        }

        byte[] bytes()
        {
            return bytes;
        }

        public long contentLength()
        {
            return bytes.length;
        }

        public void subscribe(
            java.util.concurrent.Flow.Subscriber<? super java.nio.ByteBuffer> subscriber)
        {
            final java.util.concurrent.Flow.Subscriber<java.nio.ByteBuffer> target =
                castSubscriber(subscriber);
            subscriber.onSubscribe(new java.util.concurrent.Flow.Subscription() {
                private boolean done;

                public void request(long n)
                {
                    if (done || n <= 0)
                    {
                        return;
                    }
                    done = true;
                    target.onNext(java.nio.ByteBuffer.wrap(bytes));
                    target.onComplete();
                }

                public void cancel()
                {
                    done = true;
                }
            });
        }
    }

    @SuppressWarnings("unchecked")
    private static java.util.concurrent.Flow.Subscriber<java.nio.ByteBuffer>
        castSubscriber(
            java.util.concurrent.Flow.Subscriber<? super java.nio.ByteBuffer> subscriber)
    {
        return (java.util.concurrent.Flow.Subscriber<java.nio.ByteBuffer>) subscriber;
    }
}
