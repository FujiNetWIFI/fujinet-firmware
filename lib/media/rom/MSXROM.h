#ifndef MSXROM_H
#define MSXROM_H

#include "ROMMedia.h"
#include "hash.h"

#include <optional>
#include <string>

class MSXROM : public ROMMedia
{
public:
    // An image still Unknown has no bank switching. Up to 32K loads at $4000,
    // anything bigger at $0000.
    enum class Mapper { Unknown, PlainPage0, PlainPage2, Ascii8, Ascii16, Konami, KonamiScc };

protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".rom", ".mx1", ".mx2"};

    MSXROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}

    size_result_t read(ByteBuffer &buffer, size_t length) override;
    MapperInfo mapperInfo() override;

private:
    void lookupDatabase();

    Mapper _mapper = Mapper::Unknown;
    std::optional<Hash::Stream> _sha1;
    size_t _hashed = 0;
};

#endif /* MSXROM_H */
