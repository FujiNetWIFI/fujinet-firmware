#include "ImageParser.h"

#include "ImageConversion.h"
#include "debug.h"

#include <algorithm>
#include <chrono>
#include <cstring>

namespace
{
constexpr size_t SOURCE_CHUNK_BYTES = 4096;
constexpr unsigned SOURCE_POLL_MS = 10;

// The protocol's stream as the converter's input, drained the way FNJSON::parse() does.
class ProtocolSource : public ImageSource
{
    NetworkProtocol &_protocol;
    const std::atomic<bool> &_cancel;
    nDevStatus_t _error = NDEV_STATUS::SUCCESS;

public:
    ProtocolSource(NetworkProtocol &protocol, const std::atomic<bool> &cancel)
        : _protocol(protocol), _cancel(cancel)
    {
    }

    // The protocol's last reported error.
    nDevStatus_t error() const { return _error; }

    size_t read(uint8_t *buf, size_t max) override
    {
        std::string &pending = *_protocol.receiveBuffer;

        while (max > 0 && !_cancel.load())
        {
            if (!pending.empty())
            {
                size_t count = std::min(max, pending.size());
                std::memcpy(buf, pending.data(), count);
                pending.erase(0, count);
                return count;
            }

            NetworkStatus netStatus;
            _protocol.status(&netStatus);
            // Keep the first real error: after a failed transfer later polls can say GENERAL.
            if (_error == NDEV_STATUS::SUCCESS || _error == NDEV_STATUS::END_OF_FILE)
                _error = netStatus.error;

            size_t waiting = _protocol.available();
            if (waiting > 0)
            {
                size_t chunk = std::min({waiting, SOURCE_CHUNK_BYTES, size_t{65535}});
                if (_protocol.read(static_cast<unsigned short>(chunk)) != FUJI_ERROR::NONE)
                {
                    if (_error == NDEV_STATUS::SUCCESS || _error == NDEV_STATUS::END_OF_FILE)
                        _error = _protocol.error;
                    return 0;
                }
            }
            else if (!netStatus.connected)
                return 0;
            else
                ParserWorker::sleepMilliseconds(SOURCE_POLL_MS);
        }
        return 0;
    }
};

nDevStatus_t map_image_error(IMAGE_ERROR error)
{
    switch (error)
    {
    case IMAGE_ERROR::NOT_AN_IMAGE:
    case IMAGE_ERROR::UNSUPPORTED:
        return NDEV_STATUS::UNSUPPORTED_MEDIA;
    case IMAGE_ERROR::NO_MEMORY:
    case IMAGE_ERROR::TOO_LARGE:
        return NDEV_STATUS::COULD_NOT_ALLOCATE_BUFFERS;
    default:
        return NDEV_STATUS::GENERAL;
    }
}
} // namespace

error_is_true ImageParser::setQuery(const std::string &query)
{
    if (_job != IMAGE_JOB::IDLE)
        RETURN_ERROR_AS_TRUE();

    ImageSpec next;
    if (next.parse(query) != IMAGE_ERROR::NONE)
        RETURN_ERROR_AS_TRUE();

    _spec = next;
    RETURN_SUCCESS_AS_FALSE();
}

// NET_PARSE has nothing to do: the conversion starts on the first STATUS or READ.
error_is_true ImageParser::parse() { RETURN_ERROR_AS_TRUE(); }

// Only the client's own STATUS or READ starts the job: the interrupt poll would otherwise
// start it between SET_PARSER and the QUERY that carries the description.
void ImageParser::startIfNeeded()
{
    if (_job != IMAGE_JOB::IDLE || _protocol == nullptr || _cancel.load() ||
        _protocol->fromInterrupt)
        return;

    _job = IMAGE_JOB::CONVERTING;
    if (_worker.start([this] { convert(); }).is_error())
    {
        _jobError = NDEV_STATUS::COULD_NOT_ALLOCATE_BUFFERS;
        _job = IMAGE_JOB::FAILED;
    }
}

void ImageParser::convert()
{
    auto began = std::chrono::steady_clock::now();
    ProtocolSource source(*_protocol, _cancel);
    ImageConversion conversion(source, _spec);

    IMAGE_ERROR result = conversion.run(_cancel);
    if (result == IMAGE_ERROR::NONE)
        _packet = conversion.takePacket();

    // The protocol's own error wins: a 404's HTML body is "not an image" only as a
    // consequence.
    nDevStatus_t sourceError = source.error();
    if (result == IMAGE_ERROR::NONE)
        _jobError = NDEV_STATUS::SUCCESS;
    else if (sourceError != NDEV_STATUS::SUCCESS && sourceError != NDEV_STATUS::END_OF_FILE)
        _jobError = sourceError;
    else
        _jobError = map_image_error(result);

    [[maybe_unused]] auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now() - began)
                                        .count();
    Debug_printf("ImageParser: result %s status %u packet %u bytes %ld ms\r\n",
                 image_error_name(result), (unsigned)_jobError, (unsigned)_packet.size,
                 (long)elapsed);

    _job = result == IMAGE_ERROR::NONE ? IMAGE_JOB::READY : IMAGE_JOB::FAILED;
}

size_t ImageParser::remaining() const
{ return _job == IMAGE_JOB::READY ? _packet.size - _offset : 0; }

NetworkStatus ImageParser::status()
{
    NetworkStatus netStatus;

    if (_protocol == nullptr)
    {
        netStatus.error = NDEV_STATUS::NOT_CONNECTED;
        return netStatus;
    }

    startIfNeeded();
    switch (_job)
    {
    case IMAGE_JOB::IDLE:
        // Seen only by the interrupt poll before the client's first STATUS or READ.
        if (_cancel.load())
            netStatus.error = NDEV_STATUS::INVALID_COMMAND;
        else
            netStatus.connected = 1;
        break;
    case IMAGE_JOB::CONVERTING:
        netStatus.connected = 1;
        break;
    case IMAGE_JOB::READY:
        netStatus.error = remaining() > 0 ? NDEV_STATUS::SUCCESS : NDEV_STATUS::END_OF_FILE;
        break;
    case IMAGE_JOB::FAILED:
        netStatus.error = _jobError;
        break;
    }
    return netStatus;
}

size_t ImageParser::available() { return remaining(); }

fujiError_t ImageParser::read(std::string &buffer, size_t length)
{
    startIfNeeded();
    // The bus accepted this READ before the handler ran, so waiting here is allowed.
    if (_job == IMAGE_JOB::CONVERTING)
        _worker.join();

    size_t count = std::min(length, remaining());
    if (count == 0)
        return FUJI_ERROR::UNSPECIFIED;

    buffer.assign(reinterpret_cast<const char *>(_packet.data.get()) + _offset, count);
    _offset += count;
    return FUJI_ERROR::NONE;
}

fujiError_t ImageParser::write(std::string &) { return FUJI_ERROR::UNSPECIFIED; }

off_t ImageParser::seek(off_t, int) { return -1; }

void ImageParser::stop()
{
    _cancel = true;
    _worker.join();
}
