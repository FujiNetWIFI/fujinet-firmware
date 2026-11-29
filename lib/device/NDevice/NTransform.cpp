#include "NTransform.h"

#include "TextTransform.h"

#include <map>

namespace {

typedef std::unique_ptr<NTransform> (*TransformFactory)();

template <typename T> std::unique_ptr<NTransform> make()
{
    return std::make_unique<T>();
}

// One entry per mode.
const std::map<uint8_t, TransformFactory> kTransforms = {
    {static_cast<uint8_t>(TRANSFORM::TEXT), &make<TextTransform>},
};

} // namespace

std::unique_ptr<NTransform> NTransform::create(uint8_t mode)
{
    auto entry = kTransforms.find(mode);
    if (entry == kTransforms.end())
        return nullptr;
    return entry->second();
}
