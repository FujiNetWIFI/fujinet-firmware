// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

#include "request.h"
#include "body_capture.h"

#include <esp_http_server.h>
#include <lwip/sockets.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <string>
#include <strings.h>

// Exported by esp_http_server but declared only in its private header.
extern "C" int httpd_default_recv(httpd_handle_t server, int sockfd, char *buf, size_t buf_len,
                                  int flags);

using namespace WebDav;

bool Request::parseRequest() {
    std::string s;

    s = getHeader("Overwrite");
    if (!s.empty()) {
        if (s == "F")
            overwrite = false;
        else if (s != "T")
            return false;
    }

    s = getHeader("Depth");
    if (!s.empty()) {
        if (s == "0")
            depth = DEPTH_0;
        else if (s == "1")
            depth = DEPTH_1;
        else if (s != "infinity")
            return false;
    }

    return true;
}

// The path of a URI on this server, or "" for any other.
std::string Request::localPath(const std::string &uri) {
    if (!uri.empty() && uri[0] == '/')
        return uri;

    size_t authority = uri.find("://");
    if (authority == std::string::npos)
        return "";
    authority += 3;
    size_t slash = uri.find('/', authority);
    if (slash == std::string::npos)
        return "";
    std::string host = getHeader("Host");
    if (host.empty() || strcasecmp(uri.substr(authority, slash - authority).c_str(), host.c_str()) != 0)
        return "";
    return uri.substr(slash);
}

bool Request::isChunked() {
    if (!_chunked) {
        std::string encoding = getHeader("Transfer-Encoding");
        for (char &chr : encoding)
            chr = std::tolower(static_cast<unsigned char>(chr));
        _chunked = encoding.find("chunked") != std::string::npos;
    }
    return *_chunked;
}

// The body length macOS sends along with a chunked upload, 0 if absent.
size_t Request::expectedEntityLength() {
    std::string value = getHeader("X-Expected-Entity-Length");
    size_t length = 0;
    const char *end = value.data() + value.size();
    auto parsed = std::from_chars(value.data(), end, length);
    return parsed.ec == std::errc() && parsed.ptr == end ? length : 0;
}

size_t Request::announcedLength() {
    if (!isChunked())
        return getContentLength();
    size_t expected = expectedEntityLength();
    return expected > 0 ? expected : SIZE_MAX;
}

void Request::handleExpect() {
    if (!getHeader("Expect").empty() && !body_capture_continue_sent(req))
        sendContinue();
}

int Request::breakBody() {
    _body_state = BodyState::Broken;
    return -1;
}

int Request::readBody(char *buf, int len) {
    if (_body_state == BodyState::Broken)
        return -1;
    int received = retryTimeouts([&] { return httpd_req_recv(req, buf, len); });
    return received < 0 ? breakBody() : received;
}

// Raw body bytes: those the server already took off the socket, then the socket itself.
int Request::recvRaw(char *buf, size_t len) {
    if (!_capture_loaded) {
        _captured = body_capture_get(req);
        _capture_loaded = true;
    }
    if (!_captured)
        return -1;

    if (!_captured->empty()) {
        size_t count = _captured->copy(buf, len);
        _captured->remove_prefix(count);
        return static_cast<int>(count);
    }
    return retryTimeouts([&] {
        return httpd_default_recv(req->handle, httpd_req_to_sockfd(req), buf, len, 0);
    });
}

// One line of the chunk framing without its line end, nothing on error.
std::optional<std::string> Request::readChunkLine() {
    constexpr size_t MAX_LINE = 128;
    std::string line;
    while (line.size() < MAX_LINE) {
        char chr;
        if (recvRaw(&chr, 1) != 1)
            return std::nullopt;
        if (chr == '\n') {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            return line;
        }
        line += chr;
    }
    return std::nullopt;
}

// Reads a chunk's size line, and the trailer after the last chunk. Negative on error.
int Request::readChunkSize() {
    auto line = readChunkLine();
    if (!line)
        return -1;
    int size = 0;
    const char *end = line->data() + line->size();
    auto parsed = std::from_chars(line->data(), end, size, 16);
    if (parsed.ec != std::errc() || size < 0)
        return -1;
    if (parsed.ptr != end && *parsed.ptr != ';' && *parsed.ptr != ' ' && *parsed.ptr != '\t')
        return -1;

    if (size == 0) {
        do {
            line = readChunkLine();
            if (!line)
                return -1;
        } while (!line->empty());
    }
    return size;
}

void Request::finishBody() {
    if (!isChunked()) {
        // The server only does this for the requests it answers on its own task
        _recv_tries = 1;
        char dropped[256];
        while (readBody(dropped, sizeof(dropped)) > 0)
            ;
        return;
    }
    if (_body_state == BodyState::Unterminated)
        readEnding();
    // The server still holds the start of a chunked body and would run it as the next request
    if (connectionReusable())
        body_capture_drop_read_ahead(req);
}

void Request::readEnding() {
    // Closing with the ending unread resets the connection, and the client can lose the answer
    int sockfd = httpd_req_to_sockfd(req);
    timeval usual{};
    socklen_t size = sizeof(usual);
    if (getsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &usual, &size) != 0)
        return;
    timeval brief{.tv_sec = 0, .tv_usec = 500000};
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &brief, sizeof(brief)) != 0)
        return;
    _recv_tries = 1;

    auto line = readChunkLine();
    if (line && line->empty() && readChunkSize() == 0)
        _body_state = BodyState::Ended;

    // A connection stuck with the brief timeout must not be used again
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &usual, sizeof(usual)) != 0)
        breakBody();
}

int Request::readBodyChunked(char *buf, int len) {
    if (_body_state == BodyState::Broken)
        return -1;
    if (_body_state != BodyState::Reading || len <= 0)
        return 0;

    if (_chunk_left == 0) {
        int size = readChunkSize();
        if (size < 0)
            return breakBody();
        if (size == 0) {
            _body_state = BodyState::Ended;
            return 0;
        }
        _chunk_left = size;
    }

    int received = recvRaw(buf, std::min(static_cast<size_t>(len), _chunk_left));
    if (received <= 0)
        return breakBody();
    _chunk_left -= received;
    _body_done += received;

    if (_chunk_left == 0) {
        // macOS holds back the end of the framing until it has the response
        size_t expected = expectedEntityLength();
        if (expected > 0 && _body_done >= expected) {
            _body_state = BodyState::Unterminated;
            return received;
        }
        auto line = readChunkLine();
        if (!line || !line->empty())
            return breakBody();
    }
    return received;
}
