package java.io;

// Lets a reader put bytes back so they are seen again by the next read.  Spring
// wraps request bodies in one to peek at the first byte (empty-body check), so
// the class has to behave like the JDK's: buffered and underlying bytes are
// consumed in that order, the buffer is filled from the end, and reset is
// unsupported.
public class PushbackInputStream extends FilterInputStream
{
    protected byte[] buf;
    protected int pos;

    public PushbackInputStream(InputStream in)
    {
        this(in, 1);
    }

    public PushbackInputStream(InputStream in, int size)
    {
        super(in);
        if (size <= 0)
        {
            throw new IllegalArgumentException("size <= 0");
        }
        buf = new byte[size];
        pos = size;
    }

    private void ensureOpen() throws IOException
    {
        if (in == null)
        {
            throw new IOException("Stream closed");
        }
    }

    public int read() throws IOException
    {
        ensureOpen();
        if (pos < buf.length)
        {
            return buf[pos++] & 0xff;
        }
        return in.read();
    }

    public int read(byte[] buffer) throws IOException
    {
        return read(buffer, 0, buffer.length);
    }

    public int read(byte[] buffer, int offset, int length) throws IOException
    {
        ensureOpen();
        if (buffer == null)
        {
            throw new NullPointerException();
        }
        if (offset < 0 || length < 0 || length > buffer.length - offset)
        {
            throw new IndexOutOfBoundsException();
        }
        if (length == 0)
        {
            return 0;
        }
        int available = buf.length - pos;
        if (available > 0)
        {
            int count = available < length ? available : length;
            System.arraycopy(buf, pos, buffer, offset, count);
            pos += count;
            return count;
        }
        return in.read(buffer, offset, length);
    }

    public void unread(int value) throws IOException
    {
        ensureOpen();
        if (pos == 0)
        {
            throw new IOException("Push back buffer is full");
        }
        buf[--pos] = (byte)value;
    }

    public void unread(byte[] buffer, int offset, int length) throws IOException
    {
        ensureOpen();
        if (length > pos)
        {
            throw new IOException("Push back buffer is full");
        }
        if (buffer == null)
        {
            throw new NullPointerException();
        }
        if (offset < 0 || length < 0 || length > buffer.length - offset)
        {
            throw new IndexOutOfBoundsException();
        }
        pos -= length;
        System.arraycopy(buffer, offset, buf, pos, length);
    }

    public void unread(byte[] buffer) throws IOException
    {
        unread(buffer, 0, buffer.length);
    }

    public int available() throws IOException
    {
        ensureOpen();
        int available = buf.length - pos;
        int underlying = in.available();
        return available > Integer.MAX_VALUE - underlying
            ? Integer.MAX_VALUE : available + underlying;
    }

    public long skip(long count) throws IOException
    {
        ensureOpen();
        if (count <= 0)
        {
            return 0;
        }
        long available = buf.length - pos;
        if (available > 0)
        {
            if (count <= available)
            {
                pos += (int)count;
                return count;
            }
            pos = buf.length;
            count -= available;
        }
        return available + in.skip(count);
    }

    public boolean markSupported()
    {
        return false;
    }

    public void mark(int limit)
    {
    }

    public void reset() throws IOException
    {
        throw new IOException("mark/reset not supported");
    }
}
