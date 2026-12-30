#ifndef TRACKXLATE_H
#define TRACKXLATE_H

#include "TrackTranslator.h"

// Presents Format, a BlockMedia class, as tracks. It takes one format rather than a list,
// as GCRXlate does, so a drive can still tell which format it has mounted.
template <typename Format>
class TrackXlate : public TrackTranslator
{
public:
    static constexpr auto &extensions = Format::extensions;

    using TrackTranslator::TrackTranslator;

protected:
    error_is_true attach() override
    {
        return translate(Media::open<Format>(_path, _fileh, _host, _readOnly));
    }
};

#endif /* TRACKXLATE_H */
