package java.net.http;

/**
 * A client-side HTTP request.  Instances are immutable and created through
 * {@link #newBuilder()}.
 */
public final class HttpRequest
{
    private final java.net.URI uri;
    private final String method;
    private final HttpHeaders headers;
    private final BodyPublisher bodyPublisher;
    private final java.time.Duration timeout;

    private HttpRequest(BuilderImpl builder)
    {
        this.uri = builder.uri;
        this.method = builder.method;
        this.headers = builder.buildHeaders();
        this.bodyPublisher = builder.bodyPublisher;
        this.timeout = builder.timeout;
    }

    public java.net.URI uri()
    {
        return uri;
    }

    public String method()
    {
        return method;
    }

    public HttpHeaders headers()
    {
        return headers;
    }

    public java.util.Optional<BodyPublisher> bodyPublisher()
    {
        return java.util.Optional.ofNullable(bodyPublisher);
    }

    public java.util.Optional<java.time.Duration> timeout()
    {
        return java.util.Optional.ofNullable(timeout);
    }

    public boolean expectContinue()
    {
        return false;
    }

    public java.util.Optional<HttpClient.Version> version()
    {
        return java.util.Optional.of(HttpClient.Version.HTTP_1_1);
    }

    long timeoutMillis()
    {
        return timeout == null ? -1L : timeout.toMillis();
    }

    boolean hasHeader(String name)
    {
        return headers.firstValue(name).isPresent();
    }

    public static Builder newBuilder()
    {
        return new BuilderImpl();
    }

    public static Builder newBuilder(java.net.URI uri)
    {
        return new BuilderImpl().uri(uri);
    }

    public interface Builder
    {
        Builder uri(java.net.URI uri);

        Builder header(String name, String value);

        Builder headers(String... headers);

        Builder timeout(java.time.Duration duration);

        Builder expectContinue(boolean expectContinue);

        Builder version(HttpClient.Version version);

        Builder method(String method, BodyPublisher bodyPublisher);

        Builder GET();

        Builder POST(BodyPublisher bodyPublisher);

        Builder PUT(BodyPublisher bodyPublisher);

        Builder DELETE();

        Builder HEAD();

        HttpRequest build();
    }

    public interface BodyPublisher
        extends java.util.concurrent.Flow.Publisher<java.nio.ByteBuffer>
    {
        long contentLength();
    }

    static final class BuilderImpl implements Builder
    {
        private java.net.URI uri;
        private String method = "GET";
        private BodyPublisher bodyPublisher;
        private java.time.Duration timeout;
        private final java.util.LinkedHashMap<String, java.util.List<String>>
            headerMap = new java.util.LinkedHashMap<String,
                                                    java.util.List<String>>();

        public Builder uri(java.net.URI uri)
        {
            if (uri == null)
            {
                throw new NullPointerException("uri");
            }
            this.uri = uri;
            return this;
        }

        public Builder header(String name, String value)
        {
            if (name == null || value == null)
            {
                throw new NullPointerException();
            }
            java.util.List<String> list = headerMap.get(name);
            if (list == null)
            {
                list = new java.util.ArrayList<String>();
                headerMap.put(name, list);
            }
            list.add(value);
            return this;
        }

        public Builder headers(String... headers)
        {
            if (headers == null)
            {
                throw new NullPointerException("headers");
            }
            if ((headers.length & 1) != 0)
            {
                throw new IllegalArgumentException("odd number of header values");
            }
            for (int i = 0; i < headers.length; i += 2)
            {
                header(name(headers[i]), headers[i + 1]);
            }
            return this;
        }

        public Builder timeout(java.time.Duration duration)
        {
            if (duration != null && (duration.isNegative() || duration.isZero()))
            {
                throw new IllegalArgumentException("timeout must be positive");
            }
            this.timeout = duration;
            return this;
        }

        public Builder expectContinue(boolean expectContinue)
        {
            return this;
        }

        public Builder version(HttpClient.Version version)
        {
            if (version == null)
            {
                throw new NullPointerException("version");
            }
            return this;
        }

        public Builder method(String method, BodyPublisher bodyPublisher)
        {
            if (method == null)
            {
                throw new NullPointerException("method");
            }
            if (method.length() == 0)
            {
                throw new IllegalArgumentException("empty method");
            }
            this.method = method;
            this.bodyPublisher = bodyPublisher;
            return this;
        }

        public Builder GET()
        {
            return method("GET", null);
        }

        public Builder POST(BodyPublisher bodyPublisher)
        {
            return method("POST", bodyPublisher);
        }

        public Builder PUT(BodyPublisher bodyPublisher)
        {
            return method("PUT", bodyPublisher);
        }

        public Builder DELETE()
        {
            return method("DELETE", null);
        }

        public Builder HEAD()
        {
            return method("HEAD", null);
        }

        public HttpRequest build()
        {
            if (uri == null)
            {
                throw new IllegalStateException("uri not set");
            }
            return new HttpRequest(this);
        }

        private static String name(String header)
        {
            if (header == null)
            {
                throw new NullPointerException();
            }
            return header;
        }

        HttpHeaders buildHeaders()
        {
            return new HttpHeaders(headerMap);
        }
    }
}
