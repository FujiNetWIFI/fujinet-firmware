#ifndef CLIPBOARD_SNIPPET_H
#define CLIPBOARD_SNIPPET_H

#include <cstdint>
#include <ctime>
#include <string>

// Largest snippet we will hold, in bytes.
#define CLIPBOARD_MAX_SIZE (64 * 1024)

// Where a snippet came from.
enum clipboardSource_t : uint8_t
{
    CLIPBOARD_SOURCE_COMPUTER = 0, // written by the computer over the bus
    CLIPBOARD_SOURCE_WEBUI    = 1, // written from the web interface
};

struct ClipboardSnippet
{
    std::string data;
    std::string name;                                  // optional label, e.g. an uploaded file name
    time_t created = 0;                                // wall clock time, 0 if unknown
    clipboardSource_t source = CLIPBOARD_SOURCE_COMPUTER;
    bool binary = false;                               // never translate this snippet
};

#endif /* CLIPBOARD_SNIPPET_H */
