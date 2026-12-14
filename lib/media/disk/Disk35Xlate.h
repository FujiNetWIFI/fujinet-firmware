#ifndef DISK35XLATE_H
#define DISK35XLATE_H

#include "Disk35Translator.h"

// Gives a Disk35Translator the HD20Media classes it can use as backing media,
// so a 3.5" drive can read any Mac block image that holds a floppy. They're a
// template parameter because a MediaFormats list holds classes, not objects.
template <typename BlockFormats>
class Disk35Xlate : public Disk35Translator
{
public:
    using Disk35Translator::Disk35Translator;

protected:
    error_is_true attach() override
    {
        return translate(BlockFormats::template open<HD20Media>(_path, _fileh, _host,
                                                                _readOnly, _archiveEntry));
    }
};

#endif /* DISK35XLATE_H */
