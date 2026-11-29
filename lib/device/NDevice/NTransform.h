#ifndef NTRANSFORM_H
#define NTRANSFORM_H

#include <cstdint>
#include <memory>
#include <string>

#include "fn_encoding.h"
#include "global_types.h"

// NET_TRANSFORM's aux1: what the input is converted to. 0 is reserved.
typedef enum class TRANSFORM : uint8_t {
    TEXT = 1, // UTF-8 text to a platform's text encoding
} transformMode_t;

// What a transform needs from the device, so it never reaches into NDevice.
struct TransformContext
{
    std::string eol;               // line ending of the client's platform
    TEXT_ENCODING nativeEncoding;  // the client's own text encoding
};

/**
 * Converts the device's input into a new response. One subclass per mode;
 * aux2, the option, means whatever that mode says.
 */
class NTransform
{
public:
    virtual ~NTransform() = default;

    // Convert input into output. An error leaves output unspecified.
    virtual error_is_true apply(const std::string &input, uint8_t option,
                                const TransformContext &context, std::string &output) = 0;

    // The transform for mode, or nullptr if there is none.
    static std::unique_ptr<NTransform> create(uint8_t mode);
};

#endif /* NTRANSFORM_H */
