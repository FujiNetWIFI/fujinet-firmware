#include "TextTransform.h"

error_is_true TextTransform::apply(const std::string &input, uint8_t option,
                                   const TransformContext &context, std::string &output)
{
    TEXT_ENCODING encoding = static_cast<TEXT_ENCODING>(option);

    switch (encoding)
    {
    case TEXT_ENCODING::NATIVE:
        encoding = context.nativeEncoding;
        break;
    case TEXT_ENCODING::ASCII:
    case TEXT_ENCODING::ATASCII:
    case TEXT_ENCODING::MOUSETEXT:
    case TEXT_ENCODING::COCO:
    case TEXT_ENCODING::MSX:
    case TEXT_ENCODING::PETSCII:
    case TEXT_ENCODING::CP437:
        break;
    default:
        RETURN_ERROR_AS_TRUE();
    }

    output = fn_unicode_to_encoding(input, encoding, context.eol);
    RETURN_SUCCESS_AS_FALSE();
}
