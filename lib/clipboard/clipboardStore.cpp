#include "clipboardStore.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <cstring>

#include "../../include/debug.h"

#define CLIPBOARD_FILE_PATH "/clipboard.bin"
#define CLIPBOARD_TEMP_PATH "/clipboard.tmp"
#define CLIPBOARD_FILE_VERSION 1
#define CLIPBOARD_NAME_MAX 255

struct __attribute__((packed)) ClipboardFileHeader
{
    char magic[4];     // "FNCB"
    uint8_t version;
    uint8_t source;    // clipboardSource_t
    uint8_t binary;    // 0 or 1
    uint8_t reserved;
    u32le_t created;   // seconds
    u32le_t name_len;
    u32le_t data_len;
};

void ClipboardStore::attach(FileSystem *fs)
{
    _fs = fs;
}

using FilePtr = std::unique_ptr<FILE, int (*)(FILE *)>;

success_is_true ClipboardStore::load(ClipboardSnippet &snippet)
{
    if (_fs == nullptr)
        RETURN_ERROR_AS_FALSE();

    FilePtr file(_fs->file_open(CLIPBOARD_FILE_PATH, FILE_READ), fclose);
    if (file == nullptr)
        RETURN_ERROR_AS_FALSE();

    ClipboardFileHeader header;
    if (fread(&header, sizeof(header), 1, file.get()) != 1
        || memcmp(header.magic, "FNCB", sizeof(header.magic)) != 0
        || header.version != CLIPBOARD_FILE_VERSION
        || uint32_t(header.data_len) == 0
        || uint32_t(header.data_len) > CLIPBOARD_MAX_SIZE
        || uint32_t(header.name_len) > CLIPBOARD_NAME_MAX)
    {
        Debug_printf("Clipboard: ignoring malformed %s\n", CLIPBOARD_FILE_PATH);
        RETURN_ERROR_AS_FALSE();
    }

    std::string name(header.name_len, '\0');
    std::string data(header.data_len, '\0');
    if ((!name.empty() && fread(&name[0], name.size(), 1, file.get()) != 1)
        || fread(&data[0], data.size(), 1, file.get()) != 1)
    {
        Debug_printf("Clipboard: short read from %s\n", CLIPBOARD_FILE_PATH);
        RETURN_ERROR_AS_FALSE();
    }

    snippet.data = std::move(data);
    snippet.name = std::move(name);
    snippet.created = static_cast<time_t>(uint32_t(header.created));
    snippet.source = header.source == CLIPBOARD_SOURCE_WEBUI ? CLIPBOARD_SOURCE_WEBUI
                                                             : CLIPBOARD_SOURCE_COMPUTER;
    snippet.binary = header.binary != 0;

    RETURN_SUCCESS_AS_TRUE();
}

success_is_true ClipboardStore::write_file(const char *path, const ClipboardFileHeader &header,
                                           const ClipboardSnippet &snippet)
{
    FILE *raw = _fs->file_open(path, FILE_WRITE);
    if (raw == nullptr)
        RETURN_ERROR_AS_FALSE();

    size_t name_len = header.name_len;
    success_is_true written(fwrite(&header, sizeof(header), 1, raw) == 1
                            && (name_len == 0 || fwrite(snippet.name.data(), name_len, 1, raw) == 1)
                            && fwrite(snippet.data.data(), snippet.data.size(), 1, raw) == 1);
    int close_result = fclose(raw);

    if (written.is_error() || close_result != 0)
    {
        Debug_printf("Clipboard: write to %s failed\n", path);
        _fs->remove(path);
        RETURN_ERROR_AS_FALSE();
    }

    RETURN_SUCCESS_AS_TRUE();
}

success_is_true ClipboardStore::save(const ClipboardSnippet &snippet)
{
    if (_fs == nullptr)
        RETURN_ERROR_AS_FALSE();

    if (snippet.data.empty())
    {
        if (_fs->exists(CLIPBOARD_FILE_PATH))
            return _fs->remove(CLIPBOARD_FILE_PATH);
        RETURN_SUCCESS_AS_TRUE();
    }

    ClipboardFileHeader header = {};
    memcpy(header.magic, "FNCB", sizeof(header.magic));
    header.version = CLIPBOARD_FILE_VERSION;
    header.source = snippet.source;
    header.binary = snippet.binary ? 1 : 0;
    header.created = static_cast<uint32_t>(snippet.created);
    header.name_len = static_cast<uint32_t>(std::min<size_t>(snippet.name.size(), CLIPBOARD_NAME_MAX));
    header.data_len = static_cast<uint32_t>(snippet.data.size());

    // Without room for a second copy, give up the old one rather than the new one.
    if (write_file(CLIPBOARD_TEMP_PATH, header, snippet).is_error())
    {
        Debug_printf("Clipboard: could not write %s, replacing %s in place\n",
                     CLIPBOARD_TEMP_PATH, CLIPBOARD_FILE_PATH);
        if (_fs->exists(CLIPBOARD_FILE_PATH))
            _fs->remove(CLIPBOARD_FILE_PATH);
        return write_file(CLIPBOARD_FILE_PATH, header, snippet);
    }

    if (_fs->exists(CLIPBOARD_FILE_PATH) && _fs->remove(CLIPBOARD_FILE_PATH).is_error())
    {
        Debug_printf("Clipboard: could not replace %s\n", CLIPBOARD_FILE_PATH);
        _fs->remove(CLIPBOARD_TEMP_PATH);
        RETURN_ERROR_AS_FALSE();
    }

    return _fs->rename(CLIPBOARD_TEMP_PATH, CLIPBOARD_FILE_PATH);
}
