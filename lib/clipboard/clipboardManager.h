/**
 * Clipboard manager
 *
 * Holds a single "current" clipboard entry plus a short history of the
 * snippets that preceded it. Content can be placed on the clipboard by the
 * attached computer (over the bus, via the CLIPBOARD: network protocol) or
 * from the web interface, and read back by either side.
 *
 * Text is stored with LF line endings, whatever the side that wrote it uses:
 * the CLIPBOARD: protocol adapter translates on the way in and out for the
 * computer (see lib/network-protocol/CLIPBOARD.cpp), and the web interface
 * normalizes what the browser posts. Snippets flagged as binary are never
 * translated.
 *
 * The current snippet is kept in flash and survives a restart; the history
 * does not.
 */

#ifndef CLIPBOARD_MANAGER_H
#define CLIPBOARD_MANAGER_H

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <deque>
#include <string>

#include "clipboardSnippet.h"
#include "clipboardStore.h"

// How many snippets are addressable, counting the clipboard itself: indexes
// 0 (the clipboard) through CLIPBOARD_MAX_SNIPPETS - 1 (the oldest).
#define CLIPBOARD_MAX_SNIPPETS 10

#define CLIPBOARD_SAVE_DELAY_MS 2000

class ClipboardManager
{
public:
    // ============ Contents ============

    const ClipboardSnippet &current() const { return _current; }
    bool empty() const { return _current.data.empty(); }
    size_t size() const { return _current.data.size(); }

    // Snippet by index: 0 is the current clipboard, 1..history_count() are the
    // previous snippets, newest first. Returns nullptr if index is out of range.
    const ClipboardSnippet *snippet(size_t index) const;
    size_t history_count() const { return _history.size(); }

    // Replace the clipboard. The outgoing contents, if any, are pushed onto the
    // history. Content longer than CLIPBOARD_MAX_SIZE is truncated.
    void set(std::string data, clipboardSource_t source, bool binary = false,
             const std::string &name = std::string());

    // Make a history snippet current again.
    bool restore(size_t index);

    // Empty the clipboard. The contents are pushed onto the history first, so
    // an accidental clear can still be undone from the web interface.
    void clear();

    // Empty the clipboard and forget every remembered snippet.
    void clear_all();

    // ============ Storage ============

    // Keep the current snippet on fs, and load what it already holds.
    void attach_storage(FileSystem *fs);

    // Call from the main loop: writes the clipboard once it has been
    // unchanged for CLIPBOARD_SAVE_DELAY_MS, so a run of appends is one write.
    void service();

    // ============ Translation ============

    // Normalize host supplied text (which arrives with whatever line endings
    // the browser sent) to the LF endings snippets are stored with.
    std::string normalize_host_text(const std::string &text) const;

    // ============ Presentation ============

    // A short, printable, JSON safe excerpt of a snippet.
    std::string preview(size_t index, size_t max_len = 120) const;

    // Everything the web interface needs, as a JSON document.
    std::string to_json() const;

private:
    void push_history(ClipboardSnippet &&snippet);
    void schedule_save();

    ClipboardSnippet _current;
    std::deque<ClipboardSnippet> _history; // newest first
    ClipboardStore _store;
    bool _save_pending = false;
    uint64_t _changed_at_ms = 0;
};

extern ClipboardManager fnClipboard;

#endif /* CLIPBOARD_MANAGER_H */
