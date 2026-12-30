// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2026 James Johnston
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

#include <esp_http_server.h>
#include <optional>
#include <string_view>

// esp_http_server decodes a chunked request body itself and calls the handler after its first
// byte, too late to read the framing or to answer "Expect: 100-continue". The capture is a
// session recv override that keeps the raw start of each request and sends the 100 in time.
// Request::readBodyChunked() reads on from there.

namespace WebDav
{
    // For the server's open_fn. Without memory the connection works, but refuses chunked bodies.
    void body_capture_install(httpd_handle_t server, int sockfd);

    // True when this request's "Expect: 100-continue" is already answered.
    bool body_capture_continue_sent(httpd_req_t *req);

    // Drops what the server read ahead of the handler. It keeps the start of a chunked body
    // there and never removes it itself.
    void body_capture_drop_read_ahead(httpd_req_t *req);

    // Lets the server read nothing more from this connection, so that it closes it.
    void body_capture_end_input(httpd_req_t *req);

    // The raw body bytes the server has read so far. Nothing when the request was not captured
    // whole, so a chunked body can't be read.
    std::optional<std::string_view> body_capture_get(httpd_req_t *req);
}
