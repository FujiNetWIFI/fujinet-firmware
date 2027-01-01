#ifndef FN_FSAFP_H
#define FN_FSAFP_H

#include <memory>
#include <string>

#include "fnFS.h"
#include "global_types.h"

#include "AFPSession.h"

class FileSystemAFP : public FileSystem
{
public:
    // The client must outlive the file system and every file opened through it.
    explicit FileSystemAFP(AFPClient &client);

    // afp://[user[:password]@]host[:port]/Volume[/dir].  user and password are
    // used when the URL has none.
    success_is_true start(const char *url, const char *user = nullptr,
                          const char *password = nullptr);

    // False once the server is lost, so that mounting the slot again reconnects.
    bool running() override;

    fsType type() override { return FSTYPE_AFP; }
    const char *typestring() override { return type_to_string(FSTYPE_AFP); }

    FILE *file_open(const char *path, const char *mode = FILE_READ) override;
#ifndef FNIO_IS_STDIO
    FileHandler *filehandler_open(const char *path, const char *mode = FILE_READ) override;
#endif

    bool exists(const char *path) override;
    success_is_true remove(const char *path) override;
    success_is_true rename(const char *path_from, const char *path_to) override;

    bool is_dir(const char *path) override;
    success_is_true mkdir(const char *path) override;
    success_is_true rmdir(const char *path) override;
    bool dir_exists(const char *path) override { return is_dir(path); }

protected:
    success_is_true fill_dircache(const char *path) override;

private:
    // path as lib/afp wants it: below _root, leading slash, no trailing one.
    std::string full_path(const char *path) const;

    // The kept listing would no longer match the volume.
    void drop_listing();

    // Shared with every open file, so a file outlives an unmount safely.
    std::shared_ptr<AFPSession> _session;
    // The mounted directory below the volume: empty, or "/dir" with no trailing slash.
    std::string _root;
};

#endif // FN_FSAFP_H
