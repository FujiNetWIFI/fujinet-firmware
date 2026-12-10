#ifndef GCRXLATE_H
#define GCRXLATE_H

#include "GCRTranslator.h"

// Gives a GCRTranslator the BlockMedia classes it can use as backing media, so
// GCR hardware like the Disk II can read any of them without a translator
// subclass for each format. They're a template parameter because a MediaFormats
// list holds classes, not objects.
template <typename BlockFormats>
class GCRXlate : public GCRTranslator
{
public:
    using GCRTranslator::GCRTranslator;

protected:
    error_is_true attach() override
    {
        return translate(
            BlockFormats::template open<BlockMedia>(_path, _fileh, _host, _readOnly));
    }
};

#endif /* GCRXLATE_H */
