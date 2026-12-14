#ifndef MOOFMEDIA_H
#define MOOFMEDIA_H

#include "FluxMedia.h"

class fujiHost;

// An Applesauce MOOF image of a 3.5" GCR disk: https://applesaucefdc.com/moof-reference/
class MOOFMedia : public FluxMedia
{
public:
    static constexpr const char *extensions[] = {".moof"};

    MOOFMedia(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool /*readOnly*/,
              int /*archiveEntry*/)
        : FluxMedia(path, handle) {}

    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override;

private:
    error_is_true readAt(uint32_t offset, void *buffer, size_t length);
    error_is_true readInfo();
    error_is_true loadTrack(uint8_t index);
};

#endif /* MOOFMEDIA_H */
