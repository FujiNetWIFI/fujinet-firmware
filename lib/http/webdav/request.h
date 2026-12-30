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

#include <optional>
#include <string>
#include <string_view>
#include <esp_http_server.h>

#include "string_utils.h"
#include "../../include/debug.h"

#define HTTPD_100      "100 Continue"

namespace WebDav
{

    class Request
    {
    public:
        enum Depth
        {
            DEPTH_0 = 0,
            DEPTH_1 = 1,
            DEPTH_INFINITY = 2,
        };

        Request(httpd_req_t *httpd_req)
        {
            req = httpd_req;
            path = httpd_req->uri;
            depth = DEPTH_INFINITY;
            overwrite = true;

            // Drop trailing slash from path
            if (mstr::endsWith(path, "/"))
                mstr::drop(path, 1);
        }

        bool parseRequest();
        std::string localPath(const std::string &uri);
        std::string getDestination() { return localPath(getHeader("Destination")); }

        bool isChunked();
        // Sends "100 Continue" to a client that waits for it before its body
        void handleExpect();
        // Decodes a chunked body: data bytes, 0 at its end, negative on error
        int readBodyChunked(char *buf, int len);
        // Call after the response. Reads what is left of the body, for a chunked one only the end
        // and if it comes soon, and leaves the connection ready for the next request
        void finishBody();
        // False when the connection must be closed: the body broke off, part of a chunked one is
        // still unread, or the start of the next request was read along with it
        bool connectionReusable()
        {
            if (!isChunked())
                return _body_state != BodyState::Broken;
            return _body_state == BodyState::Ended && (!_captured || _captured->empty());
        }

        std::string getPath() { return path; }
        enum Depth getDepth() { return depth; }
        bool getOverwrite() { return overwrite; }

        // Functions that depend on the underlying web server implementation
        std::string getHeader(std::string name)
        {
            size_t len = httpd_req_get_hdr_value_len(req, name.c_str());
            if (len <= 0)
                return "";

            std::string s;
            s.resize(len);
            httpd_req_get_hdr_value_str(req, name.c_str(), &s[0], len + 1);

            return s;
        }

        void sendContinue()
        {
            std::string c = "HTTP/1.1 " HTTPD_100 "\r\n\r\n";
            httpd_send(req, c.c_str(), c.length());
        }

        size_t getContentLength()
        {
            if (!req)
                return 0;

            return req->content_len;
        }

        // The length of the body as the client gave it, the largest there is when it didn't
        size_t announcedLength();

        // Up to len bytes of a body with a Content-Length, 0 at its end, negative on error
        int readBody(char *buf, int len);

    private:
        // A client may go quiet for longer than one socket timeout, but not forever
        static constexpr int RECV_TRIES = 6;

        template <typename Receive>
        int retryTimeouts(Receive receive)
        {
            for (int attempt = 0; attempt < _recv_tries; ++attempt)
            {
                int ret = receive();
                if (ret != HTTPD_SOCK_ERR_TIMEOUT)
                    return ret;
            }
            return HTTPD_SOCK_ERR_TIMEOUT;
        }

        // Unterminated: every data byte has arrived, but not the end of the framing
        enum class BodyState { Reading, Ended, Unterminated, Broken };

        size_t expectedEntityLength();
        int recvRaw(char *buf, size_t len);
        std::optional<std::string> readChunkLine();
        int readChunkSize();
        int breakBody();
        void readEnding();

        httpd_req_t *req;
        int _recv_tries = RECV_TRIES;
        std::optional<bool> _chunked;
        std::optional<std::string_view> _captured;
        bool _capture_loaded = false;
        BodyState _body_state = BodyState::Reading;
        size_t _chunk_left = 0;
        size_t _body_done = 0;

    protected:
        std::string path;
        enum Depth depth;
        bool overwrite;
    };

} // namespace