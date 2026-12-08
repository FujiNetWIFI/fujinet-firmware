#ifndef CLIPBOARD_STORE_H
#define CLIPBOARD_STORE_H

#include "clipboardSnippet.h"
#include "../../include/global_types.h"
#include "../FileSystem/fnFS.h"

struct ClipboardFileHeader;

// Keeps one snippet in a file on a FileSystem.
class ClipboardStore
{
public:
    // Non-owning. nullptr disables storage.
    void attach(FileSystem *fs);

    success_is_true load(ClipboardSnippet &snippet);
    // An empty snippet removes the file.
    success_is_true save(const ClipboardSnippet &snippet);

private:
    success_is_true write_file(const char *path, const ClipboardFileHeader &header,
                               const ClipboardSnippet &snippet);

    FileSystem *_fs = nullptr;
};

#endif /* CLIPBOARD_STORE_H */
