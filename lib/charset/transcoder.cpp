#include "transcoder.h"

#include "../fntext/fn_sanitize.h"

Transcoder::Transcoder(CHARSET from, CHARSET to, FALLBACK fallback)
    : _from(charset_for(from)), _to(charset_for(to)), _fallback(fallback)
{
}

success_is_true Transcoder::append_translit(char32_t codepoint, std::string &out) const
{
    std::string utf8;
    if (charset_for(CHARSET::UTF8).encode(codepoint, utf8).is_error())
        RETURN_ERROR_AS_FALSE();

    std::string ascii = fn_utf8_to_ascii(utf8);
    if (ascii.empty())
        RETURN_ERROR_AS_FALSE();

    // Only append if every character encodes, so a partial result never leaks out.
    std::string encoded;
    for (char chr : ascii)
    {
        if (_to.encode(static_cast<uint8_t>(chr), encoded).is_error())
            RETURN_ERROR_AS_FALSE();
    }
    out += encoded;
    RETURN_SUCCESS_AS_TRUE();
}

void Transcoder::append_replacement(std::string &out) const
{
    // If the target has no '?', the character is dropped.
    _to.encode('?', out);
}

success_is_true Transcoder::transcode(const std::string &in, std::string &out) const
{
    size_t pos = 0;
    while (pos < in.size())
    {
        char32_t codepoint = _from.decode(in, pos);
        if (codepoint != 0xFFFD && _to.encode(codepoint, out).is_success())
            continue;

        switch (_fallback)
        {
        case FALLBACK::STRICT:
            RETURN_ERROR_AS_FALSE();
        case FALLBACK::TRANSLIT:
            if (codepoint != 0xFFFD && append_translit(codepoint, out).is_success())
                break;
            append_replacement(out);
            break;
        case FALLBACK::REPLACE:
            append_replacement(out);
            break;
        case FALLBACK::SKIP:
            break;
        }
    }
    RETURN_SUCCESS_AS_TRUE();
}

std::string Transcoder::transcode(const std::string &in) const
{
    std::string out;
    transcode(in, out);
    return out;
}
