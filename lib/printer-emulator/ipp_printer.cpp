#include "ipp_printer.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <cstdint>
#include <cstdlib>

#include "../config/fnConfig.h"
#include "../../include/debug.h"
#include "../FileSystem/fnFS.h"

#ifdef ESP_PLATFORM
#include <cerrno>
#include <sys/time.h>
#include <unistd.h>
#include "lwip/netdb.h"
#include "lwip/sockets.h"

namespace
{
constexpr unsigned int IPP_DEFAULT_PORT = 631;
constexpr int IPP_SOCKET_TIMEOUT_SECONDS = 8;
constexpr size_t IPP_FILE_BUFFER_SIZE = 1024;
constexpr size_t IPP_MAX_HTTP_HEADERS = 4096;

struct IppPrinterUri
{
    std::string host;       // Host passed to DNS (IPv6 brackets removed)
    std::string hostHeader; // Host header value, including port
    std::string port;
    std::string resource;   // HTTP request target, e.g. /ipp/print
    std::string uri;        // Exact printer-uri value sent in IPP attributes
    unsigned int portNumber = IPP_DEFAULT_PORT;
};

static void append_u16(std::vector<uint8_t> &out, uint16_t value)
{
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>(value & 0xff));
}

static void append_u32(std::vector<uint8_t> &out, uint32_t value)
{
    out.push_back(static_cast<uint8_t>((value >> 24) & 0xff));
    out.push_back(static_cast<uint8_t>((value >> 16) & 0xff));
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>(value & 0xff));
}

static void append_ipp_attribute(std::vector<uint8_t> &out,
                                 const char *name, const std::string &value)
{
    const size_t nameLength = strlen(name);
    append_u16(out, static_cast<uint16_t>(nameLength));
    out.insert(out.end(), name, name + nameLength);
    append_u16(out, static_cast<uint16_t>(value.size()));
    out.insert(out.end(), value.begin(), value.end());
}

static bool parse_printer_uri(const std::string &uri, IppPrinterUri &parsed)
{
    const std::string scheme("ipp://");
    if (uri.compare(0, scheme.size(), scheme) != 0 || uri.size() > 192)
        return false;

    const size_t pathStart = uri.find('/', scheme.size());
    if (pathStart == std::string::npos || pathStart == scheme.size())
        return false;

    const std::string authority = uri.substr(scheme.size(), pathStart - scheme.size());
    parsed.resource = uri.substr(pathStart);
    parsed.uri = uri;

    if (authority.empty() || parsed.resource.empty() ||
        parsed.resource.find_first_of("?#\r\n\t ") != std::string::npos ||
        authority.find_first_of("/?#@ \r\n\t") != std::string::npos)
        return false;

    // Reject control characters and request-line delimiters in the path.
    for (unsigned char c : parsed.resource)
    {
        if (c < 0x21 || c > 0x7e || c == '#' || c == '?')
            return false;
    }

    std::string portText;
    if (authority[0] == '[')
    {
        const size_t close = authority.find(']');
        if (close == std::string::npos || close == 1)
            return false;
        parsed.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size())
        {
            if (authority[close + 1] != ':')
                return false;
            portText = authority.substr(close + 2);
        }
    }
    else
    {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos)
        {
            // Unbracketed IPv6 literals are intentionally rejected; use [addr]:port.
            if (authority.find(':') != colon)
                return false;
            parsed.host = authority.substr(0, colon);
            portText = authority.substr(colon + 1);
        }
        else
            parsed.host = authority;
    }

    if (parsed.host.empty())
        return false;

    if (!portText.empty())
    {
        char *end = nullptr;
        const unsigned long p = strtoul(portText.c_str(), &end, 10);
        if (end == portText.c_str() || *end != '\0' || p == 0 || p > 65535)
            return false;
        parsed.portNumber = static_cast<unsigned int>(p);
    }
    else if (authority.find(':') != std::string::npos && authority.back() == ':')
        return false;

    char portBuffer[8];
    snprintf(portBuffer, sizeof(portBuffer), "%u", parsed.portNumber);
    parsed.port = portBuffer;
    parsed.hostHeader = (parsed.host.find(':') != std::string::npos)
                            ? "[" + parsed.host + "]:" + parsed.port
                            : parsed.host + ":" + parsed.port;
    return true;
}

static bool send_all(int sock, const uint8_t *data, size_t length)
{
    while (length > 0)
    {
        int sent = send(sock, data, length, 0);
        if (sent <= 0)
            return false;
        data += sent;
        length -= static_cast<size_t>(sent);
    }
    return true;
}

static bool receive_exact(int sock, uint8_t *data, size_t length)
{
    while (length > 0)
    {
        int received = recv(sock, data, length, 0);
        if (received <= 0)
            return false;
        data += received;
        length -= static_cast<size_t>(received);
    }
    return true;
}

static int connect_to_ipp(const IppPrinterUri &endpoint)
{
    struct addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *results = nullptr;
    if (getaddrinfo(endpoint.host.c_str(), endpoint.port.c_str(), &hints, &results) != 0)
        return -1;

    int connectedSocket = -1;
    for (struct addrinfo *ai = results; ai != nullptr; ai = ai->ai_next)
    {
        int sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock < 0)
            continue;

        struct timeval timeout = {IPP_SOCKET_TIMEOUT_SECONDS, 0};
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        if (connect(sock, ai->ai_addr, ai->ai_addrlen) == 0)
        {
            connectedSocket = sock;
            break;
        }
        close(sock);
    }

    freeaddrinfo(results);
    return connectedSocket;
}

struct IppResponse
{
    uint16_t status = 0xffff;
    std::vector<uint8_t> body;
};

static bool read_http_response(int sock, IppResponse &response)
{
    std::string headers;
    headers.reserve(512);
    char c;
    while (headers.size() < IPP_MAX_HTTP_HEADERS)
    {
        if (!receive_exact(sock, reinterpret_cast<uint8_t *>(&c), 1))
            return false;
        headers.push_back(c);
        const size_t n = headers.size();
        if (n >= 4 && headers.compare(n - 4, 4, "\r\n\r\n") == 0)
            break;
    }
    if (headers.size() >= IPP_MAX_HTTP_HEADERS)
        return false;

    const size_t lineEnd = headers.find("\r\n");
    if (lineEnd == std::string::npos)
        return false;
    int httpStatus = 0;
    if (sscanf(headers.substr(0, lineEnd).c_str(), "HTTP/%*u.%*u %d", &httpStatus) != 1 || httpStatus != 200)
    {
        Debug_printf("IPP: HTTP response was not 200 (status %d)\r\n", httpStatus);
        return false;
    }

    size_t bodyLength = 0;
    const std::string contentLengthHeader("Content-Length:");
    size_t pos = headers.find(contentLengthHeader);
    if (pos == std::string::npos)
    {
        Debug_println("IPP: HTTP response has no Content-Length");
        return false;
    }
    pos += contentLengthHeader.size();
    while (pos < headers.size() && (headers[pos] == ' ' || headers[pos] == '\t'))
        ++pos;
    char *parseEnd = nullptr;
    const unsigned long parsedLength = strtoul(headers.c_str() + pos, &parseEnd, 10);
    if (parseEnd == headers.c_str() + pos || parsedLength < 8 || parsedLength > 16384)
        return false;
    bodyLength = static_cast<size_t>(parsedLength);
    response.body.resize(bodyLength);
    if (!receive_exact(sock, response.body.data(), response.body.size()))
        return false;
    response.status = static_cast<uint16_t>((response.body[2] << 8) | response.body[3]);
    return true;
}

#ifdef DEBUG_IPP

static uint16_t read_u16(const std::vector<uint8_t> &data, size_t pos)
{
    return static_cast<uint16_t>((data[pos] << 8) | data[pos + 1]);
}

static uint32_t read_u32(const std::vector<uint8_t> &data, size_t pos)
{
    return (static_cast<uint32_t>(data[pos]) << 24) |
           (static_cast<uint32_t>(data[pos + 1]) << 16) |
           (static_cast<uint32_t>(data[pos + 2]) << 8) |
           static_cast<uint32_t>(data[pos + 3]);
}

// Extract selected, human-readable job attributes from an IPP response.
static void log_job_attributes(const std::vector<uint8_t> &body, int &jobId)
{
    if (body.size() < 9)
        return;
    size_t pos = 8;
    std::string currentName;
    while (pos < body.size())
    {
        const uint8_t tag = body[pos++];
        if (tag == 0x03) // end-of-attributes-tag
            break;
        if (tag <= 0x0f) // delimiter/group tag
        {
            currentName.clear();
            continue;
        }
        if (pos + 2 > body.size())
            break;
        const uint16_t nameLength = read_u16(body, pos);
        pos += 2;
        if (pos + nameLength + 2 > body.size())
            break;
        if (nameLength > 0)
        {
            currentName.assign(reinterpret_cast<const char *>(&body[pos]), nameLength);
            pos += nameLength;
        }
        const uint16_t valueLength = read_u16(body, pos);
        pos += 2;
        if (pos + valueLength > body.size())
            break;
        const uint8_t *value = body.data() + pos;
        if (currentName == "job-id" && valueLength == 4)
            jobId = static_cast<int>(read_u32(body, pos));
        else if (currentName == "job-state" && valueLength == 4)
        {
            const uint32_t state = read_u32(body, pos);
            const char *stateName = state == 3 ? "pending" : state == 4 ? "pending-held" :
                                    state == 5 ? "processing" : state == 6 ? "processing-stopped" :
                                    state == 7 ? "canceled" : state == 8 ? "aborted" :
                                    state == 9 ? "completed" : "unknown";
            Debug_printf("IPP: job-state=%lu (%s)\r\n", static_cast<unsigned long>(state), stateName);
        }
        else if (currentName == "job-state-reasons" || currentName == "job-detailed-status-messages")
        {
            std::string text(reinterpret_cast<const char *>(value), valueLength);
            Debug_printf("IPP: %s=%s\r\n", currentName.c_str(), text.c_str());
        }
        pos += valueLength;
    }
}

static bool query_job_attributes(const IppPrinterUri &printer, int jobId)
{
    if (jobId <= 0)
        return false;
    std::vector<uint8_t> ipp;
    ipp.reserve(256);
    ipp.push_back(1); ipp.push_back(1);
    append_u16(ipp, 0x0009); // Get-Job-Attributes
    static uint32_t requestId = 0x10000;
    append_u32(ipp, requestId++);
    ipp.push_back(0x01); // operation-attributes-tag
    ipp.push_back(0x47); // charset
    append_ipp_attribute(ipp, "attributes-charset", "utf-8");
    ipp.push_back(0x48); // natural-language
    append_ipp_attribute(ipp, "attributes-natural-language", "en");
    ipp.push_back(0x45); // uri
    append_ipp_attribute(ipp, "printer-uri", printer.uri);
    ipp.push_back(0x21); // integer operation attribute
    const char jobIdName[] = "job-id";
    append_u16(ipp, sizeof(jobIdName) - 1);
    ipp.insert(ipp.end(), jobIdName, jobIdName + sizeof(jobIdName) - 1);
    append_u16(ipp, 4);
    append_u32(ipp, static_cast<uint32_t>(jobId));

    // requested-attributes is a multi-valued operation keyword attribute.
    const char *requested[] = {"job-state", "job-state-reasons", "job-detailed-status-messages"};
    for (size_t i = 0; i < sizeof(requested) / sizeof(requested[0]); ++i)
    {
        const size_t nameLength = i == 0 ? strlen("requested-attributes") : 0;
        ipp.push_back(0x44); // keyword
        append_u16(ipp, static_cast<uint16_t>(nameLength));
        if (nameLength)
            ipp.insert(ipp.end(), "requested-attributes", "requested-attributes" + nameLength);
        const size_t valueLength = strlen(requested[i]);
        append_u16(ipp, static_cast<uint16_t>(valueLength));
        ipp.insert(ipp.end(), requested[i], requested[i] + valueLength);
    }
    ipp.push_back(0x03);

    const int sock = connect_to_ipp(printer);
    if (sock < 0)
    {
        Debug_println("IPP: unable to connect for Get-Job-Attributes");
        return false;
    }
    char request[512];
    const int requestLength = snprintf(request, sizeof(request),
        "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: FujiNet-IPP/1.0\r\n"
        "Content-Type: application/ipp\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
        printer.resource.c_str(), printer.hostHeader.c_str(), static_cast<unsigned int>(ipp.size()));
    bool ok = requestLength > 0 && static_cast<size_t>(requestLength) < sizeof(request) &&
              send_all(sock, reinterpret_cast<const uint8_t *>(request), static_cast<size_t>(requestLength)) &&
              send_all(sock, ipp.data(), ipp.size());
    IppResponse response;
    if (ok)
        ok = read_http_response(sock, response);
    close(sock);
    if (!ok)
    {
        Debug_println("IPP: Get-Job-Attributes request failed");
        return false;
    }
    if (response.status > 0x00ff)
    {
        Debug_printf("IPP: Get-Job-Attributes failed with status 0x%04x\r\n", response.status);
        return false;
    }
    int ignoredJobId = jobId;
    log_job_attributes(response.body, ignoredJobId);
    return true;
}
#endif  // DEBUG_IPP

static bool send_ipp_document(FileSystem *fs, const char *filename,
                              const IppPrinterUri &printer, const char *mimeType)
{
    FILE *document = fs->file_open(filename, "rb");
    if (document == nullptr)
    {
        Debug_printf("IPP: unable to open print file %s\r\n", filename);
        return false;
    }

    const long fileSize = FileSystem::filesize(document);
    if (fileSize <= 0 || fseek(document, 0, SEEK_SET) != 0)
    {
        fclose(document);
        Debug_println("IPP: print file is empty or its size is unavailable");
        return false;
    }

    std::vector<uint8_t> ipp;
    ipp.reserve(256);
    ipp.push_back(1); // IPP major version
    ipp.push_back(1); // IPP minor version
    append_u16(ipp, 0x0002); // Print-Job
    static uint32_t requestId = 1;
    append_u32(ipp, requestId++);
    ipp.push_back(0x01); // operation-attributes-tag

    auto addAttribute = [&ipp](uint8_t tag, const char *name, const std::string &value)
    {
        ipp.push_back(tag);
        append_ipp_attribute(ipp, name, value);
    };

    addAttribute(0x47, "attributes-charset", "utf-8");
    addAttribute(0x48, "attributes-natural-language", "en");
    addAttribute(0x45, "printer-uri", printer.uri);
    addAttribute(0x49, "document-format", mimeType);
    addAttribute(0x42, "job-name", "FujiNet print job");
    ipp.push_back(0x03); // end-of-attributes-tag

    const int sock = connect_to_ipp(printer);
    if (sock < 0)
    {
        fclose(document);
        Debug_println("IPP: unable to connect to configured IPP server");
        return false;
    }

    char request[512];
    const unsigned long contentLength = static_cast<unsigned long>(ipp.size()) + static_cast<unsigned long>(fileSize);
    Debug_printf("IPP: submitting %s document to %s\r\n", mimeType, printer.uri.c_str());
    const int requestLength = snprintf(request, sizeof(request),
        "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: FujiNet-IPP/1.0\r\n"
        "Content-Type: application/ipp\r\nContent-Length: %lu\r\nConnection: close\r\n\r\n",
        printer.resource.c_str(), printer.hostHeader.c_str(), contentLength);

    bool success = requestLength > 0 && static_cast<size_t>(requestLength) < sizeof(request) &&
                   send_all(sock, reinterpret_cast<const uint8_t *>(request), static_cast<size_t>(requestLength)) &&
                   send_all(sock, ipp.data(), ipp.size());

    uint8_t buffer[IPP_FILE_BUFFER_SIZE];
    while (success)
    {
        const size_t count = fread(buffer, 1, sizeof(buffer), document);
        if (count == 0)
        {
            if (ferror(document))
                success = false;
            break;
        }
        success = send_all(sock, buffer, count);
    }
    fclose(document);

    IppResponse response;
    if (success)
        success = read_http_response(sock, response);
    close(sock);

    if (!success)
    {
        Debug_println("IPP: network transfer or response failed");
        return false;
    }
    if (response.status > 0x00ff)
    {
        Debug_printf("IPP: IPP Print-Job failed with status 0x%04x\r\n", response.status);
        return false;
    }

#ifdef DEBUG_IPP
    int jobId = -1;
    log_job_attributes(response.body, jobId);
    Debug_printf("IPP: submitted %ld-byte %s document to %s\r\n", fileSize, mimeType, printer.uri.c_str());
    if (jobId > 0)
    {
        Debug_printf("IPP: printer assigned job-id=%d\r\n", jobId);
        query_job_attributes(printer, jobId);
        // Query again after the printer has had time to accept or reject the job.
        sleep(1);
        query_job_attributes(printer, jobId);
    }
    else
        Debug_println("IPP: Print-Job response did not contain a job-id");
#endif

    return true;
}
} // namespace
#endif // ESP_PLATFORM

bool ipp_submit_print_job(FileSystem *fs, const char *filename, paper_t paper_type)
{
#ifdef ESP_PLATFORM
    if (fs == nullptr || filename == nullptr)
        return false;

    if (paper_type != PDF )
        return true; // RAW and TRIM are intentionally not forwarded.

    if (!Config.get_ipp_enabled())
    {
        Debug_println("IPP: forwarding is disabled; keeping local print file only");
        return true;
    }

    IppPrinterUri printer;
    const std::string printerUri = Config.get_ipp_endpoint();
    if (!parse_printer_uri(printerUri, printer))
    {
        Debug_println("IPP: invalid printer URI; configure ipp://host:631/resource/path");
        return false;
    }

    const char *mimeType = "application/pdf";
    return send_ipp_document(fs, filename, printer, mimeType);
#else
    (void)fs;
    (void)filename;
    (void)paper_type;
    return false;
#endif
}
