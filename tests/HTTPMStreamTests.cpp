// Downloads through Meatloaf's HTTP streams, from a web server that says how
// long a file is or sends it in chunks without saying.

#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "esp_http_client.h"
#include "iec/drive.h"
#include "../meatloaf/disk/d64.h"
#include "../meatloaf/network/http.h"
#include "cbm_defines.h"

namespace
{

constexpr uint8_t DEVICE_NUMBER = 8;
constexpr uint8_t LOAD_CHANNEL = 0;
constexpr size_t CHUNK_SIZE = 1500;

struct WebServer
{
    std::string body;
    bool sends_length = true;
    bool knows_ranges = false;
    size_t with_headers = 0;               // how much of the body arrives with the headers
    size_t breaks_off_at = std::string::npos;
    bool goes_quiet = false;               // breaks off without closing: a timeout, no error event
    bool redirects = false;                // answers the first URL with another one
    int redirect_status = HttpStatus_Found;
    int redirects_to_itself = 0;           // the other URL's, before it sends the file
    int failing_tries = 0;                 // connections that fail before one succeeds
    int status_after_break = 0;            // of every answer once one broke off, -1 for no answer
};

WebServer server;
bool server_broke_off;                     // the last answer, at breaks_off_at
esp_http_client_method_t last_method;      // of the last request

std::string make_body(size_t length)
{
    std::string body(length, '\0');
    for (size_t idx = 0; idx < length; idx++)
        body[idx] = static_cast<char>(idx * 7 + idx / 256);
    return body;
}

class TestDrive : public iecDrive
{
public:
    TestDrive() : iecDrive(DEVICE_NUMBER) {}
    using iecDrive::open;
    using iecDrive::read;
    using iecDrive::close;
};

// The HTTP file system, which a host build doesn't have, for as long as this lives.
class HTTPMounted
{
public:
    HTTPMounted() { MFSOwner::availableFS.push_back(&_fs); }
    ~HTTPMounted() { MFSOwner::availableFS.pop_back(); }

private:
    HTTPMFileSystem _fs;
};

std::unique_ptr<MStream> open_stream()
{
    server_broke_off = false;
    auto stream = std::make_unique<HTTPMStream>("http://example.com/game.prg");
    MStream *opened = stream.get();
    REQUIRE(opened->open(std::ios_base::in));
    return stream;
}

std::string read_to_end(MStream &stream)
{
    std::string data;
    uint8_t buffer[200];
    int empty_reads = 0;
    while (!stream.eos())
    {
        uint32_t got = stream.read(buffer, sizeof(buffer));
        data.append(reinterpret_cast<char *>(buffer), got);
        if (got == 0)
            REQUIRE(++empty_reads < 3);
    }
    return data;
}

std::string load(TestDrive &drive)
{
    std::string data;
    uint8_t buffer[64];
    bool eoi = false;
    while (!eoi)
    {
        uint8_t got = drive.read(LOAD_CHANNEL, buffer, sizeof(buffer), &eoi);
        if (got == 0)
            break;
        data.append(reinterpret_cast<char *>(buffer), got);
    }
    return data;
}

} // namespace

struct esp_http_client
{
    esp_http_client_config_t config;
    std::string url;
    std::string range;
    int status = -1;
    int64_t content_length = -1;
    std::string body;                      // what this answer carries
    size_t received = 0;
    size_t cached = 0;                     // received with the headers, not read yet
    std::string left_over;                 // of an earlier answer, comes in front of the next one
    bool complete = false;

    void dispatch(esp_http_client_event_id_t id, int data_len = 0, const std::string &key = "",
                  const std::string &value = "")
    {
        std::string header_key = key;
        std::string header_value = value;
        esp_http_client_event_t event = {};
        event.event_id = id;
        event.client = this;
        event.data_len = data_len;
        event.user_data = config.user_data;
        event.header_key = header_key.data();
        event.header_value = header_value.data();
        config.event_handler(&event);
    }

    void send_length(size_t length)
    {
        content_length = length;
        dispatch(HTTP_EVENT_ON_HEADER, 0, "Content-Length", std::to_string(length));
    }

    // Up to `len` more bytes of the body, never past the end of a chunk
    size_t receive(size_t len)
    {
        len = std::min({len, body.size() - received, CHUNK_SIZE - received % CHUNK_SIZE});
        if (server.breaks_off_at != std::string::npos)
        {
            len = std::min(len, server.breaks_off_at - received);
            server_broke_off = received + len == server.breaks_off_at;
        }
        received += len;
        if (len > 0)
            dispatch(HTTP_EVENT_ON_DATA, static_cast<int>(len));
        return len;
    }
};

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config)
{
    auto *client = new esp_http_client;
    client->config = *config;
    return client;
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client)
{
    delete client;
    return ESP_OK;
}

esp_err_t esp_http_client_set_url(esp_http_client_handle_t client, const char *url)
{
    client->url = url;
    return ESP_OK;
}

esp_err_t esp_http_client_set_method(esp_http_client_handle_t client,
                                     esp_http_client_method_t method)
{
    client->config.method = method;
    return ESP_OK;
}

esp_err_t esp_http_client_set_header(esp_http_client_handle_t client, const char *key,
                                     const char *value)
{
    if (strcmp(key, "Range") == 0)
        client->range = value;
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t client, int)
{
    client->status = -1;
    client->content_length = -1;
    client->left_over += client->body.substr(client->received - client->cached, client->cached);
    client->body.clear();
    client->received = 0;
    client->cached = 0;
    client->complete = false;
    bool is_gone = server_broke_off && server.status_after_break < 0;
    if (server.failing_tries > 0 || is_gone)
    {
        if (!is_gone)
            server.failing_tries--;
        client->dispatch(HTTP_EVENT_ERROR);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t esp_http_client_close(esp_http_client_handle_t)
{
    return ESP_OK;
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client)
{
    last_method = client->config.method;
    bool is_moved = client->url == "http://example.com/moved.prg";
    if (server.redirects && (!is_moved || server.redirects_to_itself > 0))
    {
        if (is_moved)
            server.redirects_to_itself--;
        client->status = server.redirect_status;
        client->dispatch(HTTP_EVENT_ON_HEADER, 0, "Location", "http://example.com/moved.prg");
        client->body = "moved";
        client->send_length(client->body.size());
        client->cached = client->receive(client->body.size());
        return client->content_length;
    }

    if (server_broke_off && server.status_after_break > 0)
    {
        client->status = server.status_after_break;
        client->body = "sorry";
        client->send_length(client->body.size());
        return client->content_length;
    }

    unsigned long first = 0;
    unsigned long last = 0;
    client->status = HttpStatus_Ok;
    client->body = server.body;
    if (server.knows_ranges && sscanf(client->range.c_str(), "bytes=%lu-%lu", &first, &last) == 2)
    {
        if (first >= server.body.size())
        {
            client->status = 416;
            client->body.clear();
        }
        else
        {
            client->status = 206;
            client->body = server.body.substr(first, last - first + 1);
            last = first + client->body.size() - 1;
            client->dispatch(HTTP_EVENT_ON_HEADER, 0, "Content-Range",
                             "bytes " + std::to_string(first) + "-" + std::to_string(last) + "/"
                                 + std::to_string(server.body.size()));
        }
    }
    if (server.sends_length)
        client->send_length(client->body.size());

    if (client->config.method == HTTP_METHOD_HEAD)
        client->body.clear();
    client->cached = client->receive(server.with_headers);
    return std::max<int64_t>(client->content_length, 0);
}

int esp_http_client_get_status_code(esp_http_client_handle_t client)
{
    return client->status;
}

int64_t esp_http_client_get_content_length(esp_http_client_handle_t client)
{
    return client->content_length;
}

bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client)
{
    return client->complete;
}

int esp_http_client_read(esp_http_client_handle_t client, char *buffer, int len)
{
    if (!client->left_over.empty())
    {
        size_t got = client->left_over.copy(buffer, len);
        client->left_over.erase(0, got);
        return static_cast<int>(got);
    }

    size_t wanted = len;
    size_t start = client->received - client->cached;
    size_t got = std::min(wanted, client->cached);
    client->cached -= got;
    while (got < wanted)
    {
        size_t more = client->receive(wanted - got);
        if (more == 0)
            break;
        got += more;
    }
    memcpy(buffer, client->body.data() + start, got);

    if (got < wanted)
    {
        // The end of a body without a length comes after its last byte
        client->complete = client->received == client->body.size();
        if (got == 0 && !client->complete)
        {
            if (server.goes_quiet)
                return -ESP_ERR_HTTP_EAGAIN;
            client->dispatch(HTTP_EVENT_ERROR);
            return ESP_FAIL;
        }
    }
    return static_cast<int>(got);
}

int esp_http_client_write(esp_http_client_handle_t, const char *, int len)
{
    return len;
}

TEST_CASE("a download without a length arrives whole")
{
    // Nothing of the body, part of the first chunk, or all of it with the headers
    for (size_t with_headers : {0, 100, 1500})
    {
        // The end of the file in and at the end of a read
        for (size_t length : {4321, 4400})
        {
            CAPTURE(with_headers);
            CAPTURE(length);
            server = WebServer{make_body(length)};
            server.sends_length = false;
            server.with_headers = with_headers;
            auto stream = open_stream();
            CHECK(stream->size() == 0);
            CHECK(read_to_end(*stream) == server.body);
            CHECK(stream->available() == 0);
            CHECK(stream->error() == 0);
        }
    }
}

TEST_CASE("a download with a length arrives whole")
{
    for (bool knows_ranges : {false, true})
    {
        CAPTURE(knows_ranges);
        server = WebServer{make_body(4321)};
        server.knows_ranges = knows_ranges;
        auto stream = open_stream();
        CHECK(stream->size() == 4321);
        CHECK(read_to_end(*stream) == server.body);
        CHECK(stream->error() == 0);
    }
}

TEST_CASE("a redirect's length is not the length of the file")
{
    server = WebServer{make_body(4321)};
    server.sends_length = false;
    server.redirects = true;
    auto stream = open_stream();
    CHECK(stream->size() == 0);
}

TEST_CASE("a redirect's text is not part of the file")
{
    for (bool sends_length : {true, false})
    {
        CAPTURE(sends_length);
        server = WebServer{make_body(4321)};
        server.sends_length = sends_length;
        server.redirects = true;
        auto stream = open_stream();
        CHECK(read_to_end(*stream) == server.body);
        CHECK(stream->error() == 0);
    }
}

TEST_CASE("every kind of redirect leads to the file")
{
    for (int status : {301, 302, 303, 307, 308})
    {
        CAPTURE(status);
        server = WebServer{make_body(4321)};
        server.redirects = true;
        server.redirect_status = status;
        auto stream = open_stream();
        CHECK(read_to_end(*stream) == server.body);
        CHECK(stream->error() == 0);
    }
}

TEST_CASE("a download stops after ten redirects")
{
    for (int status : {HttpStatus_MovedPermanently, HttpStatus_Found})
    {
        CAPTURE(status);
        server = {};
        server.body = make_body(5000);
        server.redirects = true;
        server.redirect_status = status;
        server.redirects_to_itself = 9;
        CHECK(read_to_end(*open_stream()) == server.body);

        server.redirects_to_itself = 10;
        server_broke_off = false;
        std::unique_ptr<MStream> stream = std::make_unique<HTTPMStream>("http://example.com/game.prg");
        CHECK_FALSE(stream->open(std::ios_base::in));
        CHECK(stream->error() != 0);
    }
}

TEST_CASE("a redirected upload stays an upload")
{
    for (int status : {307, 308})
    {
        CAPTURE(status);
        server = WebServer{};
        server.redirects = true;
        server.redirect_status = status;
        HTTPMStream stream("http://example.com/game.prg");
        MStream &opened = stream;
        CHECK(opened.open(std::ios_base::out));
        CHECK(stream.url == "http://example.com/moved.prg");
        CHECK(last_method == HTTP_METHOD_POST);
    }
}

TEST_CASE("a download without a length that breaks off ends with an error")
{
    for (bool goes_quiet : {false, true})
    {
        CAPTURE(goes_quiet);
        server = WebServer{make_body(4321)};
        server.sends_length = false;
        server.breaks_off_at = 2000;
        server.goes_quiet = goes_quiet;
        auto stream = open_stream();
        CHECK(read_to_end(*stream) == server.body.substr(0, 2000));
        CHECK(stream->error() != 0);
    }
}

TEST_CASE("a download the server doesn't finish ends with an error")
{
    // No answer to the next request, an error page, or the file from its start again
    for (int status : {-1, 404, 0})
    {
        for (bool goes_quiet : {false, true})
        {
            // In and at the end of a read
            for (size_t breaks_off_at : {2000, 2100})
            {
                CAPTURE(status);
                CAPTURE(goes_quiet);
                CAPTURE(breaks_off_at);
                server = WebServer{make_body(4321)};
                server.breaks_off_at = breaks_off_at;
                server.goes_quiet = goes_quiet;
                server.status_after_break = status;
                auto stream = open_stream();
                CHECK(read_to_end(*stream) == server.body.substr(0, breaks_off_at));
                CHECK(stream->error() != 0);

                uint8_t buffer[10];
                CHECK(stream->read(buffer, sizeof(buffer)) == 0);
            }
        }
    }
}

TEST_CASE("a download from a server that sends nothing more ends with an error")
{
    server = WebServer{make_body(4321)};
    server.knows_ranges = true;
    server.breaks_off_at = 0;
    auto stream = open_stream();
    CHECK(read_to_end(*stream).empty());
    CHECK(stream->error() != 0);
}

TEST_CASE("a download that breaks off goes on where it stopped")
{
    for (int failing_tries : {0, 1})
    {
        CAPTURE(failing_tries);
        server = WebServer{make_body(4321)};
        server.knows_ranges = true;
        server.breaks_off_at = 100;
        auto stream = open_stream();
        server.failing_tries = failing_tries;
        CHECK(read_to_end(*stream) == server.body);
        CHECK(stream->error() == 0);
    }
}

TEST_CASE("a download can be read again once the server is back")
{
    server = WebServer{make_body(4321)};
    server.knows_ranges = true;
    server.breaks_off_at = 100;
    server.status_after_break = -1;
    auto stream = open_stream();
    CHECK(read_to_end(*stream).size() == 100);
    CHECK(stream->error() != 0);

    server.breaks_off_at = std::string::npos;
    server_broke_off = false;
    REQUIRE(stream->position(0));
    CHECK(read_to_end(*stream) == server.body);
    CHECK(stream->error() == 0);
}

TEST_CASE("a file on a disk image ends with an error when the server goes away")
{
    // A file of two sectors, the directory on track 18
    constexpr size_t SECTOR_SIZE = 256;
    constexpr size_t DIRECTORY = 358 * SECTOR_SIZE;
    std::string image(174848, '\0');
    image.replace(0, 2, {1, 1});
    image.replace(SECTOR_SIZE, 2, {0, '\xFF'});
    image.replace(DIRECTORY - SECTOR_SIZE, 3, {18, 1, 'A'});
    image.replace(DIRECTORY, 32, std::string(32, '\xA0'));
    image.replace(DIRECTORY, 9, {0, '\xFF', '\x82', 1, 0, 'G', 'A', 'M', 'E'});
    image.replace(DIRECTORY + 30, 2, {2, 0});

    for (uint32_t read_before : {0, 200})
    {
        CAPTURE(read_before);
        server = WebServer{image};
        server.knows_ranges = true;
        server.status_after_break = -1;
        std::shared_ptr<MStream> download = open_stream();
        D64MStream disk(download);
        MStream &file = disk;
        REQUIRE(file.seekPath("game"));
        uint8_t buffer[200];
        REQUIRE(file.read(buffer, read_before) == read_before);
        CHECK(file.error() == 0);

        server_broke_off = true;
        read_to_end(file);
        CHECK(file.error() != 0);
    }
}

TEST_CASE("a download that connects on the second try ends without an error")
{
    server = WebServer{make_body(4321)};
    server.sends_length = false;
    server.failing_tries = 1;
    auto stream = open_stream();
    CHECK(read_to_end(*stream) == server.body);
    CHECK(stream->error() == 0);
}

TEST_CASE("an empty file has nothing to read")
{
    server = WebServer{};
    auto stream = open_stream();
    CHECK(stream->size() == 0);
    CHECK(stream->eos());
}

TEST_CASE("a download without a length can be read again from the start")
{
    server = WebServer{make_body(4321)};
    server.sends_length = false;
    auto stream = open_stream();
    read_to_end(*stream);
    REQUIRE(stream->position(0));
    CHECK(read_to_end(*stream) == server.body);
}

TEST_CASE("a LOAD over HTTP gets the whole file")
{
    HTTPMounted http;
    for (bool sends_length : {true, false})
    {
        // The end of the file in and at the end of the drive's buffer
        for (size_t length : {4321, 4608})
        {
            CAPTURE(sends_length);
            CAPTURE(length);
            server = WebServer{make_body(length)};
            server.sends_length = sends_length;
            TestDrive drive;
            REQUIRE(drive.open(LOAD_CHANNEL, "HTTP://EXAMPLE.COM/GAME.PRG"));
            CHECK(load(drive) == server.body);
            CHECK_FALSE(drive.hasError());
            drive.close(LOAD_CHANNEL);
        }
    }
}

TEST_CASE("a LOAD of an empty file over HTTP finds no file")
{
    HTTPMounted http;
    server = WebServer{};
    TestDrive drive;
    CHECK_FALSE(drive.open(LOAD_CHANNEL, "HTTP://EXAMPLE.COM/GAME.PRG"));
    CHECK(drive.hasError());
}

TEST_CASE("a LOAD from a server that goes away ends with an error")
{
    HTTPMounted http;
    // In and at the end of the drive's buffer
    for (size_t breaks_off_at : {2000, 2048})
    {
        CAPTURE(breaks_off_at);
        server = WebServer{make_body(4321)};
        server.breaks_off_at = breaks_off_at;
        server.status_after_break = -1;
        server_broke_off = false;
        TestDrive drive;
        REQUIRE(drive.open(LOAD_CHANNEL, "HTTP://EXAMPLE.COM/GAME.PRG"));
        CHECK(load(drive) == server.body.substr(0, breaks_off_at));
        CHECK(drive.getStatusCode() == ST_DRIVE_NOT_READY);
        drive.close(LOAD_CHANNEL);
    }
}
