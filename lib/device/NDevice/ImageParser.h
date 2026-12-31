#ifndef IMAGEPARSER_H
#define IMAGEPARSER_H

#include "NParser.h"
#include "BackgroundJob.h"
#include "ImagePacket.h"
#include "ImageSpec.h"

#include <atomic>
#include <memory>

enum class IMAGE_JOB : uint8_t
{
    IDLE,
    CONVERTING,
    READY,
    FAILED,
};

// Converts the open stream to a screen packet in the background and serves the packet.
// While the worker runs, only the worker touches the protocol.
class ImageParser : public NParser
{
    // The default description until the client sends one.
    ImageSpec _spec;

    std::atomic<IMAGE_JOB> _job{IMAGE_JOB::IDLE};
    std::atomic<bool> _cancel{false};
    BackgroundJob _worker{"imgconv"};

    // Written by the worker before it leaves CONVERTING.
    ImagePacket _packet;
    nDevStatus_t _jobError = NDEV_STATUS::SUCCESS;
    size_t _offset = 0;

    // Kept here because the worker may be using the protocol's own flag.
    bool _fromInterrupt = false;

    void startIfNeeded();
    void convert();
    size_t remaining() const;

public:
    ImageParser(NetworkProtocol *protocol, NResponseBuffer &response)
        : NParser(protocol, response)
    {
    }
    ~ImageParser() override { stop(); }

    error_is_true setQuery(const std::string &query) override;
    error_is_true parse() override;

    fujiError_t read(std::string &buffer, size_t length) override;
    fujiError_t write(std::string &buffer) override;
    size_t available() override;
    off_t seek(off_t offset, int whence) override;
    NetworkStatus status() override;
    void setFromInterrupt(bool fromInterrupt) override { _fromInterrupt = fromInterrupt; }
    void stop() override;
};

#endif /* IMAGEPARSER_H */
