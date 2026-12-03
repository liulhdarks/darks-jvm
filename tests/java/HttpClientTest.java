import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URI;
import java.net.http.BodyHandlers;
import java.net.http.BodyPublishers;
import java.net.http.HttpClient;
import java.net.http.HttpRequest;
import java.net.http.HttpResponse;
import java.nio.charset.StandardCharsets;
import java.time.Duration;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.CompletableFuture;

// Loopback test for the plaintext HTTP/1.1 java.net.http client: request
// building, Content-Length and chunked responses, response headers, status
// codes and sendAsync.
public class HttpClientTest
{
    private static int checks;
    private static int failures;

    private static void check(String name, boolean condition)
    {
        checks++;
        if (!condition)
        {
            failures++;
            System.out.println("FAIL " + name);
        }
    }

    public static void main(String[] args) throws Throwable
    {
        LoopbackServer server = new LoopbackServer(5);
        Thread serverThread = new Thread(server);
        serverThread.start();
        int port = server.port();

        HttpClient client = HttpClient.newBuilder()
            .connectTimeout(Duration.ofSeconds(10))
            .followRedirects(HttpClient.Redirect.NEVER)
            .build();
        check("client version", client.version() == HttpClient.Version.HTTP_1_1);

        String base = "http://127.0.0.1:" + port;

        HttpRequest helloRequest = HttpRequest.newBuilder(URI.create(base + "/hello"))
            .GET()
            .header("X-Request", "probe")
            .build();
        check("request uri", helloRequest.uri().toString().equals(base + "/hello"));
        check("request method", "GET".equals(helloRequest.method()));
        check("request body absent", !helloRequest.bodyPublisher().isPresent());

        HttpResponse<String> hello = client.send(helloRequest, BodyHandlers.ofString());
        check("hello status", hello.statusCode() == 200);
        check("hello body", "hello".equals(hello.body()));
        check("hello header value",
              "alpha".equals(hello.headers().firstValue("x-probe").orElse(null)));
        check("hello duplicate headers",
              hello.headers().allValues("X-Dup").size() == 2);
        check("hello response request identity", hello.request() == helloRequest);
        check("hello response uri", hello.uri().equals(helloRequest.uri()));
        check("hello response version", hello.version() == HttpClient.Version.HTTP_1_1);

        HttpRequest echoRequest = HttpRequest.newBuilder(URI.create(base + "/echo"))
            .POST(BodyPublishers.ofString("payload"))
            .header("Content-Type", "text/plain")
            .header("X-Request", "post-probe")
            .build();
        HttpResponse<String> echo = client.send(echoRequest, BodyHandlers.ofString());
        check("echo status", echo.statusCode() == 200);
        check("echo body and request header",
              "echo:payload|post-probe".equals(echo.body()));

        HttpResponse<String> chunked = client.send(
            HttpRequest.newBuilder(URI.create(base + "/chunked")).GET().build(),
            BodyHandlers.ofString());
        check("chunked status", chunked.statusCode() == 200);
        check("chunked body", "chunk1chunk2".equals(chunked.body()));

        HttpResponse<String> missing = client.send(
            HttpRequest.newBuilder(URI.create(base + "/missing")).GET().build(),
            BodyHandlers.ofString());
        check("missing status", missing.statusCode() == 404);
        check("missing body", "missing".equals(missing.body()));

        CompletableFuture<HttpResponse<byte[]>> async = client.sendAsync(
            HttpRequest.newBuilder(URI.create(base + "/hello")).GET().build(),
            BodyHandlers.ofByteArray());
        HttpResponse<byte[]> asyncResponse = async.join();
        check("async status", asyncResponse.statusCode() == 200);
        check("async body",
              "hello".equals(new String(asyncResponse.body(), StandardCharsets.UTF_8)));

        serverThread.join(10000);
        check("server served every request", server.served() == 5);

        HttpClient shutdownClient = HttpClient.newHttpClient();
        shutdownClient.shutdown();
        check("shutdown state", shutdownClient.isShutdown());

        System.out.println("http-client: ok checks=" + checks
                           + " failures=" + failures);
        if (failures != 0)
        {
            System.exit(1);
        }
    }

    private static final class LoopbackServer implements Runnable
    {
        private final ServerSocket server;
        private final int expected;
        private volatile int served;

        LoopbackServer(int expected) throws IOException
        {
            this.server = new ServerSocket(0);
            this.expected = expected;
        }

        int port()
        {
            return server.getLocalPort();
        }

        int served()
        {
            return served;
        }

        public void run()
        {
            try
            {
                for (int i = 0; i < expected; i++)
                {
                    Socket socket = server.accept();
                    try
                    {
                        socket.setSoTimeout(10000);
                        handle(socket);
                        served++;
                    }
                    finally
                    {
                        socket.close();
                    }
                }
            }
            catch (IOException e)
            {
                System.out.println("loopback server failed: " + e.getMessage());
            }
            finally
            {
                try
                {
                    server.close();
                }
                catch (IOException ignored)
                {
                }
            }
        }

        private void handle(Socket socket) throws IOException
        {
            InputStream input = socket.getInputStream();
            String requestLine = readLine(input);
            if (requestLine == null)
            {
                return;
            }
            Map<String, String> headers = new LinkedHashMap<String, String>();
            String line;
            while ((line = readLine(input)) != null && line.length() > 0)
            {
                int colon = line.indexOf(':');
                if (colon > 0)
                {
                    headers.put(line.substring(0, colon).trim().toLowerCase(),
                                line.substring(colon + 1).trim());
                }
            }
            int contentLength = 0;
            String declaredLength = headers.get("content-length");
            if (declaredLength != null)
            {
                contentLength = Integer.parseInt(declaredLength);
            }
            byte[] body = new byte[contentLength];
            int offset = 0;
            while (offset < contentLength)
            {
                int n = input.read(body, offset, contentLength - offset);
                if (n <= 0)
                {
                    break;
                }
                offset += n;
            }

            String path = pathOf(requestLine);
            if (path.equals("/hello"))
            {
                writeResponse(socket, 200, "OK", "hello", false,
                              "X-Probe: alpha\r\nX-Dup: one\r\nX-Dup: two\r\n");
            }
            else if (path.equals("/echo"))
            {
                String requestValue = headers.get("x-request");
                String echoed = "echo:" + new String(body, StandardCharsets.UTF_8)
                    + "|" + (requestValue == null ? "" : requestValue);
                writeResponse(socket, 200, "OK", echoed, false,
                              "X-Method: POST\r\n");
            }
            else if (path.equals("/chunked"))
            {
                writeResponse(socket, 200, "OK", "chunk1chunk2", true, "");
            }
            else
            {
                writeResponse(socket, 404, "Not Found", "missing", false, "");
            }
        }

        private static String pathOf(String requestLine)
        {
            int first = requestLine.indexOf(' ');
            if (first < 0)
            {
                return "/";
            }
            int second = requestLine.indexOf(' ', first + 1);
            return second < 0
                ? requestLine.substring(first + 1)
                : requestLine.substring(first + 1, second);
        }

        private static void writeResponse(Socket socket, int status, String reason,
                                          String body, boolean chunked,
                                          String extraHeaders) throws IOException
        {
            OutputStream output = socket.getOutputStream();
            StringBuilder head = new StringBuilder();
            head.append("HTTP/1.1 ").append(status).append(' ').append(reason)
                .append("\r\n");
            head.append("Server: darks-jvm\r\n");
            head.append(extraHeaders);
            if (chunked)
            {
                head.append("Transfer-Encoding: chunked\r\n");
            }
            else
            {
                head.append("Content-Length: ").append(body.length())
                    .append("\r\n");
            }
            head.append("Connection: close\r\n\r\n");
            output.write(head.toString().getBytes(StandardCharsets.ISO_8859_1));
            if (chunked)
            {
                byte[] first = "chunk1".getBytes(StandardCharsets.ISO_8859_1);
                byte[] second = "chunk2".getBytes(StandardCharsets.ISO_8859_1);
                writeChunk(output, first);
                writeChunk(output, second);
                output.write("0\r\n\r\n".getBytes(StandardCharsets.ISO_8859_1));
            }
            else
            {
                output.write(body.getBytes(StandardCharsets.ISO_8859_1));
            }
            output.flush();
        }

        private static void writeChunk(OutputStream output, byte[] chunk)
            throws IOException
        {
            output.write((Integer.toHexString(chunk.length) + "\r\n")
                             .getBytes(StandardCharsets.ISO_8859_1));
            output.write(chunk);
            output.write("\r\n".getBytes(StandardCharsets.ISO_8859_1));
        }

        private static String readLine(InputStream input) throws IOException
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
    }
}
