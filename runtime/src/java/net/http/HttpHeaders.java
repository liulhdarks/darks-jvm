package java.net.http;

/**
 * Read-only view of an HTTP message's header fields.  Names are matched
 * case-insensitively, as required by RFC 7230.
 */
public final class HttpHeaders
{
    private final java.util.LinkedHashMap<String, java.util.List<String>> values;

    HttpHeaders(java.util.LinkedHashMap<String, java.util.List<String>> values)
    {
        this.values = values;
    }

    public java.util.Optional<String> firstValue(String name)
    {
        java.util.List<String> all = allValues(name);
        if (all.isEmpty())
        {
            return java.util.Optional.<String>empty();
        }
        return java.util.Optional.of(all.get(0));
    }

    public java.util.OptionalLong firstValueAsLong(String name)
    {
        java.util.Optional<String> value = firstValue(name);
        if (!value.isPresent())
        {
            return java.util.OptionalLong.empty();
        }
        return java.util.OptionalLong.of(Long.parseLong(value.get()));
    }

    public java.util.List<String> allValues(String name)
    {
        if (name == null)
        {
            throw new NullPointerException("name");
        }
        for (java.util.Map.Entry<String, java.util.List<String>> entry
                 : values.entrySet())
        {
            if (entry.getKey().equalsIgnoreCase(name))
            {
                return java.util.Collections.unmodifiableList(entry.getValue());
            }
        }
        return java.util.Collections.emptyList();
    }

    public java.util.Map<String, java.util.List<String>> map()
    {
        java.util.LinkedHashMap<String, java.util.List<String>> copy =
            new java.util.LinkedHashMap<String, java.util.List<String>>();
        for (java.util.Map.Entry<String, java.util.List<String>> entry
                 : values.entrySet())
        {
            copy.put(entry.getKey(),
                     java.util.Collections.unmodifiableList(entry.getValue()));
        }
        return java.util.Collections.unmodifiableMap(copy);
    }

    public String toString()
    {
        return values.toString();
    }
}
