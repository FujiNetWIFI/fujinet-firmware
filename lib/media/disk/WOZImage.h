#ifndef WOZIMAGE_H
#define WOZIMAGE_H

#include "FluxMedia.h"

class fujiHost;

// An Applesauce WOZ1 or WOZ2 image: https://applesaucefdc.com/woz/reference2/
class WOZImage : public FluxMedia
{
public:
    static constexpr const char *extensions[] = {".woz"};

    WOZImage(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool /*readOnly*/)
        : FluxMedia(path, handle) {}

    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override;

private:
    // Each loads the track an entry of the TRKS chunk describes.
    error_is_true loadWOZ1Track(uint8_t index);
    error_is_true loadWOZ2Track(uint8_t index);

    error_is_true readAt(uint32_t offset, void *buffer, size_t length);
    error_is_true loadBits(uint8_t index, uint32_t offset, uint32_t byteCount,
                           uint32_t bitCount);
};

#endif /* WOZIMAGE_H */
