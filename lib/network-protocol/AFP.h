#ifndef NETWORKPROTOCOLAFP_H
#define NETWORKPROTOCOLAFP_H

#include <string>
#include <vector>

#include "FS.h"

#include "AFPFile.h"
#include "AFPSession.h"

// AFP://host[:port]/Volume/path.  With no volume, a directory open lists the
// server's volumes.
class NetworkProtocolAFP : public NetworkProtocolFS
{
public:
    // The client must outlive the protocol.
    NetworkProtocolAFP(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf,
                       AFPClient &client);

    fujiError_t rename(PeoplesUrlParser *url) override;
    fujiError_t del(PeoplesUrlParser *url) override;
    fujiError_t mkdir(PeoplesUrlParser *url) override;
    fujiError_t rmdir(PeoplesUrlParser *url) override;

    // Counts back from the end for SEEK_END, as the other file protocols do.
    off_t seek(off_t position, int whence) override;

protected:
    fujiError_t mount(PeoplesUrlParser *url) override;
    fujiError_t umount() override;
    fujiError_t open_file_handle() override;
    fujiError_t close_file_handle() override;
    fujiError_t read_file_handle(uint8_t *buf, unsigned short len) override;
    fujiError_t write_file_handle(uint8_t *buf, unsigned short len) override;
    fujiError_t open_dir_handle() override;
    fujiError_t read_dir_entry(char *buf, unsigned short len) override;
    fujiError_t close_dir_handle() override;
    fujiError_t stat() override;
    void fserror_to_error() override;

private:
    AFPSession _session;
    AFPFile _file{_session};
    std::vector<AFPDirEntry> _entries;
    size_t _next_entry = 0;
    int _afp_error = 0; // 0, or the negative errno of the last lib/afp call that failed

    // FUJI_ERROR::NONE when afp_error is 0; otherwise records it and sets error.
    fujiError_t report(int afp_error);

    // Runs one lib/afp call on the volume that url names, then lets go of it.
    template <typename Call>
    fujiError_t with_volume(PeoplesUrlParser *url, Call call);
};

#endif /* NETWORKPROTOCOLAFP_H */
