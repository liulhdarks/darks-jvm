package java.net.http;

final class HttpResponseImpl<T> implements HttpResponse<T>
{
    private final int statusCode;
    private final HttpRequest request;
    private final HttpHeaders headers;
    private final T body;

    HttpResponseImpl(int statusCode, HttpRequest request, HttpHeaders headers,
                     T body)
    {
        this.statusCode = statusCode;
        this.request = request;
        this.headers = headers;
        this.body = body;
    }

    public int statusCode()
    {
        return statusCode;
    }

    public HttpRequest request()
    {
        return request;
    }

    public HttpHeaders headers()
    {
        return headers;
    }

    public T body()
    {
        return body;
    }

    public java.net.URI uri()
    {
        return request.uri();
    }

    public HttpClient.Version version()
    {
        return HttpClient.Version.HTTP_1_1;
    }

    static final class ResponseInfoImpl implements HttpResponse.ResponseInfo
    {
        private final int statusCode;
        private final HttpHeaders headers;
        private final HttpRequest request;

        ResponseInfoImpl(int statusCode, HttpHeaders headers,
                         HttpRequest request)
        {
            this.statusCode = statusCode;
            this.headers = headers;
            this.request = request;
        }

        public int statusCode()
        {
            return statusCode;
        }

        public HttpHeaders headers()
        {
            return headers;
        }

        public HttpRequest request()
        {
            return request;
        }

        public java.util.Optional<HttpResponse<?>> previousResponse()
        {
            return java.util.Optional.<HttpResponse<?>>empty();
        }
    }
}
