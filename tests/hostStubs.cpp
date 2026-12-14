// An in-memory fujiHost, apart from the bus stubs so a test that has no bus can link it.

#include "hostStubs.h"
#include "fujiHost.h"

HostFiles host_files;

// A host serving host_files.
void fujiHost::set_type(fujiHostType type) { _type = type; }
const char *fujiHost::get_prefix() { return host_files.prefix.c_str(); }

bool fujiHost::file_exists(const char *path)
{
    return host_files.files.count(path) != 0;
}

fnFile *fujiHost::fnfile_open(const char *path, char *, int, const char *)
{
    auto found = host_files.files.find(path);
    if (found == host_files.files.end())
        return nullptr;
    host_files.opened.push_back(MemFile::sharing(found->second));
    host_files.opened.back()->readOnly = host_files.readOnly;
    return host_files.opened.back().get();
}

file_size_t fujiHost::file_size(fnFile *filehandle)
{
    long here = fnio::ftell(filehandle);
    fnio::fseek(filehandle, 0, SEEK_END);
    long size = fnio::ftell(filehandle);
    fnio::fseek(filehandle, here, SEEK_SET);
    return file_size_t(size);
}
