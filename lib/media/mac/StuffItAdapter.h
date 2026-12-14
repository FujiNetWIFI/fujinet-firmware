#ifdef BUILD_MAC
#ifndef STUFFIT_ADAPTER_H
#define STUFFIT_ADAPTER_H

#include <memory>

#include "disk/HD20Media.h"
#include "mediaTypeSIT.h"

// An HD20 volume unpacked into PSRAM from a StuffIt, BinHex, or MacBinary
// archive, until archives are browsed as directories instead. The HD20Media
// class for the image's container serves it.
class StuffItAdapter : public HD20Media
{
public:
  static constexpr const char *extensions[] = {".sit", ".sea", ".hqx", ".bin"};

  // archiveEntry: which disk image of the archive, 1-based; 0 = the first
  StuffItAdapter(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly,
                 int archiveEntry)
    : HD20Media(path, handle, host, readOnly, archiveEntry), _archive(archiveEntry) {}

  error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;
  error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;
  error_is_true readTags(uint32_t block, ByteBuffer &tags) override;
  error_is_true writeTags(uint32_t block, const ByteBuffer &tags) override;
  error_is_true close() override;
  int imageCount() const override { return _archive.image_count(); }

protected:
  error_is_true attach() override;

private:
  // Declared first so it outlives the backing media's stream over its PSRAM
  MediaTypeSIT _archive;
  std::unique_ptr<HD20Media> _backingMedia;

  template <typename Container>
  std::unique_ptr<HD20Media> openAs(fnFile *image);
};

#endif // STUFFIT_ADAPTER_H
#endif // BUILD_MAC
