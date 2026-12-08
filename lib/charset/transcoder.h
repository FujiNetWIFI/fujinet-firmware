#pragma once

#include "charset.h"

#include <string>

// What to do when the target charset cannot encode a character; mirrors iconv's
// default, //TRANSLIT, a '?' substitute and //IGNORE.
enum class FALLBACK : uint8_t
{
    STRICT,
    TRANSLIT,
    REPLACE,
    SKIP,
};

class Transcoder
{
public:
    Transcoder(CHARSET from, CHARSET to, FALLBACK fallback = FALLBACK::TRANSLIT);

    // STRICT stops at the first unmappable character and returns an error; out keeps
    // what was converted before it.
    success_is_true transcode(const std::string &in, std::string &out) const;

    // Never fails: a STRICT error just truncates the result.
    std::string transcode(const std::string &in) const;

private:
    success_is_true append_translit(char32_t codepoint, std::string &out) const;
    void append_replacement(std::string &out) const;

    const Charset &_from;
    const Charset &_to;
    FALLBACK _fallback;
};
