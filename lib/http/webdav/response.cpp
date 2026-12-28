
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

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "response.h"

using namespace WebDav;

void Response::setDavHeaders() {
    setHeader("DAV", "1, 2");
    setHeader("MS-Author-Via", "DAV");
    setHeader("Allow", "COPY,DELETE,GET,HEAD,LOCK,MKCOL,MOVE,OPTIONS,PROPFIND,PROPPATCH,PUT,UNLOCK");
    setHeader("Public", "COPY,DELETE,GET,HEAD,LOCK,MKCOL,MOVE,OPTIONS,PROPFIND,PROPPATCH,PUT,UNLOCK");
    setHeader("Access-Control-Allow-Origin", "*");
    setHeader("Access-Control-Allow-Headers", "*");
    setHeader("Access-Control-Allow-Methods", "*");
    // No "Connection: close" — persistent connections let bulk WebDAV
    // transfers reuse one TCP connection for thousands of requests instead
    // of paying a handshake + slow-start per PROPFIND/PUT/PROPPATCH. Idle
    // sessions are reclaimed by lru_purge_enable in the httpd config.
}

void Response::setHeader(std::string header, std::string value) {
    headers[header] = value;
}

void Response::setHeader(std::string header, size_t value) {
    char tmp[32];
    snprintf(tmp, sizeof(tmp), "%zu", value);
    headers[header] = tmp;
}

const char *Response::statusText(int code) {
    switch (code) {
    case 200: return "200 OK";
    case 201: return "201 Created";
    case 204: return "204 No Content";
    case 206: return "206 Partial Content";
    case 207: return "207 Multi-Status";
    case 400: return "400 Bad Request";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 408: return "408 Request Timeout";
    case 409: return "409 Conflict";
    case 412: return "412 Precondition Failed";
    case 415: return "415 Unsupported Media Type";
    case 416: return "416 Range Not Satisfiable";
    case 423: return "423 Locked";
    case 500: return "500 Internal Server Error";
    case 501: return "501 Not Implemented";
    case 503: return "503 Service Unavailable";
    case 507: return "507 Insufficient Storage";
    default:
        Debug_printv("unhandled[%d]", code);
        return "500 Internal Server Error";
    }
}

std::string Response::headerBlock(const std::string &lengthField) {
    setDavHeaders();
    std::string block = std::string("HTTP/1.1 ") + statusText(_status) + "\r\n";
    for (const auto &header : headers)
        block += header.first + ": " + header.second + "\r\n";
    _headers_sent = true;
    return block + lengthField + "\r\n";
}

success_is_true Response::sendRaw(const char *buf, size_t len) {
    while (len > 0) {
        int sent = httpd_send(req, buf, len);
        if (sent <= 0)
            RETURN_ERROR_AS_FALSE();
        buf += sent;
        len -= sent;
    }
    RETURN_SUCCESS_AS_TRUE();
}

static std::string lengthField(int status, size_t length) {
    // RFC 9110 8.6: a 204 has no Content-Length
    return status == 204 ? "" : "Content-Length: " + std::to_string(length) + "\r\n";
}

success_is_true Response::sendHeaders(size_t contentLength) {
    std::string block = headerBlock(lengthField(_status, contentLength));
    return sendRaw(block.data(), block.size());
}

success_is_true Response::sendBody(const char *buf, ssize_t len) {
    if (len == -1)
        len = strlen(buf);
    std::string block = headerBlock(lengthField(_status, len));
    block.append(buf, len);
    return sendRaw(block.data(), block.size());
}

success_is_true Response::sendChunk(const char *buf, ssize_t len) {
    if (len == -1)
        len = strlen(buf);
    // An empty chunk would end the body
    if (len == 0)
        RETURN_SUCCESS_AS_TRUE();

    std::string block;
    if (!_headers_sent)
        block = headerBlock("Transfer-Encoding: chunked\r\n");
    char size[16];
    snprintf(size, sizeof(size), "%zx\r\n", static_cast<size_t>(len));
    block += size;
    block.append(buf, len);
    block += "\r\n";
    return sendRaw(block.data(), block.size());
}

success_is_true Response::closeChunk() {
    std::string block;
    if (!_headers_sent)
        block = headerBlock("Transfer-Encoding: chunked\r\n");
    block += "0\r\n\r\n";
    return sendRaw(block.data(), block.size());
}
