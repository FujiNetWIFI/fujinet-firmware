#ifndef IPP_SENDER_H
#define IPP_SENDER_H

#include "printer_emulator.h"

class FileSystem;

// Submit a completed printer output file to the configured IPP printer URI.
// Only PDF and ASCII output types are supported.
bool ipp_submit_print_job(FileSystem *fs, const char *filename, paper_t paper_type, const std::string &uri);

#endif // IPP_SENDER_H
