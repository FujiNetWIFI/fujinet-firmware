#ifndef TEXTTRANSFORM_H
#define TEXTTRANSFORM_H

#include "NTransform.h"

/** TRANSFORM::TEXT: UTF-8 to the TEXT_ENCODING in the option. */
class TextTransform : public NTransform
{
public:
    error_is_true apply(const std::string &input, uint8_t option,
                        const TransformContext &context, std::string &output) override;
};

#endif /* TEXTTRANSFORM_H */
