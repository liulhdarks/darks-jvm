package java.net.http;

/**
 * Plaintext HTTP/1.1 client implementation.  Each request uses its own
 * {@link java.net.Socket}; the response is parsed without any look-ahead so
 * that Content-Length and chunked bodies can be read byte-exactly.
 */
final class HttpClientImpl extends HttpClient
{
    private final long connectTimeoutMillis;
    private final Redirect redirect;
    private volatile boolean shutdown;
    private volatile boolean terminated;

    HttpClientImpl(long connectTimeoutMillis, Redirect redirect)
    {
        this.connectTimeoutMillis = connectTimeoutMillis;
        this.redirect = redirect == null ? Redirect.NEVER : redirect;
    }

    public java.util.Optional<java.time.Duration> connectTimeout()
    {
        if (connectTimeoutMillis < 0)
        {
            return java.util.Optional.<java.time.Duration>empty();
        }
        return java.util.Optional.of(
            java.time.Duration.ofMillis(connectTimeoutMillis));
    }

    public Redirect followRedirects()
    {
        return redirect;
    }

    public Version version()
    {
        return Version.HTTP_1_1;
    }

    public boolean isShutdown()
    {
        return shutdown;
    }

    public void shutdown()
    {
        shutdown = true;
        terminated = true;
    }

    public boolean awaitTermination(java.time.Duration duration)
    {
        return terminated;
    }

    public void close()
    {
        shutdown();
    }

    public <T> HttpResponse<T> send(HttpRequest request,
                                    HttpResponse.BodyHandler<T> handler)
        throws java.io.IOException, InterruptedException
    {
        if (request == null)
        {
            throw new NullPointerException("request");
        }
        if (handler == null)
        {
            throw new NullPointerException("responseBodyHandler");
        }
        if (shutdown)
        {
            throw new java.io.IOException("client is shut down");
        }
        java.net.URI uri = request.uri();
        String scheme = uri.getScheme();
        if (scheme == null || !scheme.equalsIgnoreCase("http"))
        {
            throw new IllegalArgumentException(
                "only http:// URIs are supported: " + uri);
        }
        String host = uri.getHost();
        if (host == null || host.length() == 0)
        {
            throw new IllegalArgumentException("URI has no host: " + uri);
        }
        int port = uri.getPort();
        if (port < 0)
        {
            port = 80;
        }
        String path = uri.getPath();
        if (path == null || path.length() == 0)
        {
            path = "/";
        }
        String query = uri.getQuery();
        if (query != null && query.length() > 0)
        {
            path = path + "?" + query;
        }

        byte[] requestBody = requestBody(request);
        java.net.Socket socket = new java.net.Socket();
        try
        {
            int connectTimeout = request.timeoutMillis() >= 0
                ? (int) request.timeoutMillis() : (int) connectTimeoutMillis;
            if (connectTimeout >= 0)
            {
                socket.connect(new java.net.InetSocketAddress(host, port),
                               connectTimeout);
            }
            else
            {
                socket.connect(new java.net.InetSocketAddress(host, port));
            }
            int readTimeout = request.timeoutMillis() >= 0
                ? (int) request.timeoutMillis() : (int) connectTimeoutMillis;
            if (readTimeout > 0)
            {
                socket.setSoTimeout(readTimeout);
            }

            java.io.OutputStream output = socket.getOutputStream();
            StringBuilder head = new StringBuilder();
            head.append(request.method()).append(' ').append(path)
                .append(" HTTP/1.1\r\n");
            if (!request.hasHeader("Host"))
            {
                head.append("Host: ").append(host);
                if (port != 80)
                {
                    head.append(':').append(port);
                }
                head.append("\r\n");
            }
            java.util.Map<String, java.util.List<String>> sentHeaders =
                request.headers().map();
            for (java.util.Map.Entry<String, java.util.List<String>> entry
                     : sentHeaders.entrySet())
            {
                String name = entry.getKey();
                if (name.equalsIgnoreCase("Host")
                    || name.equalsIgnoreCase("Content-Length")
                    || name.equalsIgnoreCase("Transfer-Encoding")
                    || name.equalsIgnoreCase("Connection"))
                {
                    continue;
                }
                java.util.List<String> values = entry.getValue();
                for (int i = 0; i < values.size(); i++)
                {
                    head.append(name).append(": ").append(values.get(i))
                        .append("\r\n");
                }
            }
            if (request.bodyPublisher().isPresent()
                || "POST".equalsIgnoreCase(request.method())
                || "PUT".equalsIgnoreCase(request.method()))
            {
                head.append("Content-Length: ").append(requestBody.length)
                    .append("\r\n");
            }
            head.append("Connection: close\r\n\r\n");
            output.write(head.toString().getBytes(
                java.nio.charset.StandardCharsets.ISO_8859_1));
            if (requestBody.length > 0)
            {
                output.write(requestBody);
            }
            output.flush();

            java.io.InputStream input = socket.getInputStream();
            String statusLine = readLine(input);
            if (statusLine == null)
            {
                throw new java.io.IOException("empty response from server");
            }
            int statusCode = parseStatus(statusLine);
            java.util.LinkedHashMap<String, java.util.List<String>> rawHeaders =
                new java.util.LinkedHashMap<String, java.util.List<String>>();
            String line;
            while ((line = readLine(input)) != null && line.length() > 0)
            {
                int colon = line.indexOf(':');
                if (colon <= 0)
                {
                    continue;
                }
                String name = line.substring(0, colon).trim();
                String value = line.substring(colon + 1).trim();
                java.util.List<String> list = rawHeaders.get(name);
                if (list == null)
                {
                    list = new java.util.ArrayList<String>();
                    rawHeaders.put(name, list);
                }
                list.add(value);
            }
            HttpHeaders headers = new HttpHeaders(rawHeaders);

            HttpResponse.BodySubscriber<T> subscriber = handler.apply(
                new HttpResponseImpl.ResponseInfoImpl(statusCode, headers,
                                                      request));
            byte[] responseBody;
            boolean noBody = "HEAD".equalsIgnoreCase(request.method())
                || statusCode == 204 || statusCode == 304 || statusCode < 200;
            if (noBody)
            {
                responseBody = new byte[0];
            }
            else
            {
                String transferEncoding =
                    headerValue(rawHeaders, "Transfer-Encoding");
                if (transferEncoding != null
                    && transferEncoding.toLowerCase().indexOf("chunked") >= 0)
                {
                    responseBody = readChunked(input);
                }
                else
                {
                    String contentLength = headerValue(rawHeaders,
                                                       "Content-Length");
                    if (contentLength != null)
                    {
                        responseBody = readExactly(input,
                                                   Integer.parseInt(contentLength.trim()));
                    }
                    else
                    {
                        responseBody = readToEnd(input);
                    }
                }
            }

            subscriber.onSubscribe(new java.util.concurrent.Flow.Subscription() {
                public void request(long n)
                {
                }

                public void cancel()
                {
                }
            });
            java.util.List<java.nio.ByteBuffer> chunks =
                new java.util.ArrayList<java.nio.ByteBuffer>();
            chunks.add(java.nio.ByteBuffer.wrap(responseBody));
            subscriber.onNext(chunks);
            subscriber.onComplete();
            T body = subscriber.getBody().toCompletableFuture().join();
            return new HttpResponseImpl<T>(statusCode, request, headers, body);
        }
        catch (java.net.SocketTimeoutException e)
        {
            throw new HttpTimeoutException("request timed out: " + e.getMessage());
        }
        finally
        {
            try
            {
                socket.close();
            }
            catch (java.io.IOException ignored)
            {
            }
        }
    }

    public <T> java.util.concurrent.CompletableFuture<HttpResponse<T>> sendAsync(
        final HttpRequest request,
        final HttpResponse.BodyHandler<T> handler)
    {
        if (request == null)
        {
            throw new NullPointerException("request");
        }
        if (handler == null)
        {
            throw new NullPointerException("responseBodyHandler");
        }
        return java.util.concurrent.CompletableFuture.supplyAsync(
            new java.util.function.Supplier<HttpResponse<T>>() {
                public HttpResponse<T> get()
                {
                    try
                    {
                        return send(request, handler);
                    }
                    catch (java.io.IOException e)
                    {
                        throw new java.util.concurrent.CompletionException(e);
                    }
                    catch (InterruptedException e)
                    {
                        Thread.currentThread().interrupt();
                        throw new java.util.concurrent.CompletionException(e);
                    }
                }
            });
    }

    private static byte[] requestBody(HttpRequest request)
    {
        if (!request.bodyPublisher().isPresent())
        {
            return new byte[0];
        }
        HttpRequest.BodyPublisher publisher = request.bodyPublisher().get();
        if (!(publisher instanceof BodyPublishers.BytesPublisher))
        {
            throw new IllegalArgumentException(
                "unsupported request body publisher");
        }
        return ((BodyPublishers.BytesPublisher) publisher).bytes();
    }

    private static int parseStatus(String statusLine)
        throws java.io.IOException
    {
        int first = statusLine.indexOf(' ');
        if (first < 0 || first + 1 >= statusLine.length())
        {
            throw new java.io.IOException("malformed status line: " + statusLine);
        }
        int second = statusLine.indexOf(' ', first + 1);
        String code = second < 0
            ? statusLine.substring(first + 1)
            : statusLine.substring(first + 1, second);
        try
        {
            return Integer.parseInt(code.trim());
        }
        catch (NumberFormatException e)
        {
            throw new java.io.IOException("malformed status code: " + statusLine);
        }
    }

    private static String headerValue(
        java.util.LinkedHashMap<String, java.util.List<String>> headers,
        String name)
    {
        for (java.util.Map.Entry<String, java.util.List<String>> entry
                 : headers.entrySet())
        {
            if (entry.getKey().equalsIgnoreCase(name) && !entry.getValue().isEmpty())
            {
                return entry.getValue().get(0);
            }
        }
        return null;
    }

    private static String readLine(java.io.InputStream input)
        throws java.io.IOException
    {
        StringBuilder line = new StringBuilder();
        boolean read = false;
        int b;
        while ((b = input.read()) != -1)
        {
            read = true;
            if (b == '\n')
            {
                int length = line.length();
                if (length > 0 && line.charAt(length - 1) == '\r')
                {
                    line.setLength(length - 1);
                }
                return line.toString();
            }
            line.append((char) (b & 0xFF));
        }
        if (!read)
        {
            return null;
        }
        return line.toString();
    }

    private static byte[] readExactly(java.io.InputStream input, int length)
        throws java.io.IOException
    {
        byte[] data = new byte[length];
        int offset = 0;
        while (offset < length)
        {
            int n = input.read(data, offset, length - offset);
            if (n <= 0)
            {
                throw new java.io.IOException("unexpected end of response body");
            }
            offset += n;
        }
        return data;
    }

    private static byte[] readToEnd(java.io.InputStream input)
        throws java.io.IOException
    {
        java.io.ByteArrayOutputStream buffer =
            new java.io.ByteArrayOutputStream();
        byte[] chunk = new byte[4096];
        int n;
        while ((n = input.read(chunk, 0, chunk.length)) > 0)
        {
            buffer.write(chunk, 0, n);
        }
        return buffer.toByteArray();
    }

    private static byte[] readChunked(java.io.InputStream input)
        throws java.io.IOException
    {
        java.io.ByteArrayOutputStream buffer =
            new java.io.ByteArrayOutputStream();
        while (true)
        {
            String sizeLine = readLine(input);
            if (sizeLine == null)
            {
                break;
            }
            int semicolon = sizeLine.indexOf(';');
            if (semicolon >= 0)
            {
                sizeLine = sizeLine.substring(0, semicolon);
            }
            sizeLine = sizeLine.trim();
            if (sizeLine.length() == 0)
            {
                continue;
            }
            int size = Integer.parseInt(sizeLine, 16);
            if (size == 0)
            {
                String trailer;
                while ((trailer = readLine(input)) != null
                       && trailer.length() > 0)
                {
                }
                break;
            }
            byte[] chunk = readExactly(input, size);
            buffer.write(chunk, 0, chunk.length);
            readLine(input);
        }
        return buffer.toByteArray();
    }

    static final class BuilderImpl implements Builder
    {
        private Version version = Version.HTTP_1_1;
        private Redirect redirect = Redirect.NEVER;
        private long connectTimeoutMillis = -1L;
        private java.util.concurrent.Executor executor;

        public Builder version(Version version)
        {
            if (version == null)
            {
                throw new NullPointerException("version");
            }
            this.version = version;
            return this;
        }

        public Builder followRedirects(Redirect policy)
        {
            if (policy == null)
            {
                throw new NullPointerException("policy");
            }
            this.redirect = policy;
            return this;
        }

        public Builder connectTimeout(java.time.Duration duration)
        {
            if (duration != null)
            {
                if (duration.isNegative() || duration.isZero())
                {
                    throw new IllegalArgumentException(
                        "connectTimeout must be positive");
                }
                connectTimeoutMillis = duration.toMillis();
            }
            return this;
        }

        public Builder executor(java.util.concurrent.Executor executor)
        {
            this.executor = executor;
            return this;
        }

        public HttpClient build()
        {
            if (version == Version.HTTP_2)
            {
                throw new UnsupportedOperationException(
                    "HTTP/2 is not supported; use HTTP_1_1");
            }
            return new HttpClientImpl(connectTimeoutMillis, redirect);
        }
    }
}
