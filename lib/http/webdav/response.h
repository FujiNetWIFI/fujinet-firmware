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

#pragma once

#include <string>
#include <vector>
#include <map>

#include <esp_http_server.h>

#include "../../include/debug.h"
#include "../../include/global_types.h"

namespace WebDav
{

    class MultiStatusResponse
    {
    public:
        std::string href;
        std::string status;
        std::map<std::string, std::string> props;
        bool isCollection = false;
    };

    class Response
    {
    public:
        Response(httpd_req_t *httpd_req) {
            req = httpd_req;
        }
        ~Response() {}

        void setDavHeaders();
        void setHeader(std::string header, std::string value);
        void setHeader(std::string header, size_t value);

        // Status line for a code the server produces, 500 for any other
        static const char *statusText(int code);

        // httpd_resp_send() puts the status, each header and each chunk's framing in packets of
        // their own. These write a response in as few packets as they can, so nothing may go
        // through httpd_resp_* as well.
        void setStatus(int code) { _status = code; }
        void setContentType(const char *type) { setHeader("Content-Type", type); }

        bool isSent() const { return _headers_sent; }

        success_is_true sendHeaders(size_t contentLength);
        success_is_true sendRaw(const char *buf, size_t len);
        // The first chunk takes the headers with it
        success_is_true sendChunk(const char *buf, ssize_t len = -1);
        success_is_true closeChunk();
        success_is_true sendBody(const char *buf, ssize_t len = -1);
        success_is_true closeBody() { return sendBody("", 0); }

    private:
        std::string headerBlock(const std::string &lengthField);

        httpd_req_t *req;
        int _status = 200;
        bool _headers_sent = false;
        std::map<std::string, std::string> headers;
    };

} // namespace
