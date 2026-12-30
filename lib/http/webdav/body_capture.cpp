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

#include "body_capture.h"

#include <esp_heap_caps.h>

#include <algorithm>
#include <cctype>
#include <new>

// Exported by esp_http_server but not in its public header. httpd_recv() is in no header, the
// other two are in the private esp_httpd_priv.h.
extern "C" int httpd_default_recv(httpd_handle_t server, int sockfd, char *buf, size_t buf_len,
                                  int flags);
extern "C" int httpd_recv(httpd_req_t *req, char *buf, size_t buf_len);
extern "C" int httpd_default_send(httpd_handle_t server, int sockfd, const char *buf,
                                  size_t buf_len, int flags);

namespace WebDav
{
    namespace
    {
        // Must hold the largest request head plus the body bytes read along with it
        constexpr size_t CAPTURE_SIZE = 4096;
        constexpr std::string_view HEADERS_END = "\r\n\r\n";

        struct BodyCapture
        {
            size_t length;
            bool overflow;
            bool answered;       // a response went out, so the next byte starts a new request
            bool expect_checked;
            bool continue_sent;
            bool dropping;       // reads end here instead of at the socket
            char data[CAPTURE_SIZE];

            void restart()
            {
                length = 0;
                overflow = answered = expect_checked = continue_sent = dropping = false;
            }

            std::string_view text() const { return {data, length}; }
        };

        BodyCapture *capture_of(httpd_req_t *req)
        {
            return static_cast<BodyCapture *>(
                httpd_sess_get_transport_ctx(req->handle, httpd_req_to_sockfd(req)));
        }

        bool wants_continue(std::string_view headers)
        {
            constexpr std::string_view EXPECT = "\r\nexpect:";
            constexpr std::string_view VALUE = "100-continue";
            auto same = [](char left, char right) {
                return std::tolower(static_cast<unsigned char>(left)) == right;
            };

            auto field = std::search(headers.begin(), headers.end(), EXPECT.begin(), EXPECT.end(),
                                     same);
            if (field == headers.end())
                return false;
            auto value = std::find_if(field + EXPECT.size(), headers.end(),
                                      [](char chr) { return chr != ' ' && chr != '\t'; });
            return static_cast<size_t>(headers.end() - value) >= VALUE.size()
                && std::equal(VALUE.begin(), VALUE.end(), value,
                              [&](char right, char left) { return same(left, right); });
        }

        void answer_expect(httpd_handle_t server, int sockfd, BodyCapture &capture)
        {
            if (capture.expect_checked || capture.overflow)
                return;
            size_t end = capture.text().find(HEADERS_END);
            if (end == std::string_view::npos)
                return;
            capture.expect_checked = true;
            if (!wants_continue(capture.text().substr(0, end)))
                return;

            constexpr std::string_view CONTINUE = "HTTP/1.1 100 Continue\r\n\r\n";
            capture.continue_sent = httpd_default_send(server, sockfd, CONTINUE.data(),
                                                       CONTINUE.size(), 0)
                == static_cast<int>(CONTINUE.size());
        }

        int capture_recv(httpd_handle_t server, int sockfd, char *buf, size_t buf_len, int flags)
        {
            auto *capture = static_cast<BodyCapture *>(httpd_sess_get_transport_ctx(server, sockfd));
            if (capture && capture->dropping)
                return 0;
            int received = httpd_default_recv(server, sockfd, buf, buf_len, flags);
            if (!capture || received <= 0)
                return received;

            if (capture->answered)
                capture->restart();
            if (static_cast<size_t>(received) > CAPTURE_SIZE - capture->length)
                capture->overflow = true;
            if (!capture->overflow)
            {
                std::copy_n(buf, received, capture->data + capture->length);
                capture->length += received;
            }
            answer_expect(server, sockfd, *capture);
            return received;
        }

        int ended_recv(httpd_handle_t, int, char *, size_t, int)
        {
            return 0;
        }

        int capture_send(httpd_handle_t server, int sockfd, const char *buf, size_t buf_len,
                         int flags)
        {
            auto *capture = static_cast<BodyCapture *>(httpd_sess_get_transport_ctx(server, sockfd));
            if (capture)
                capture->answered = true;
            return httpd_default_send(server, sockfd, buf, buf_len, flags);
        }
    }

    void body_capture_install(httpd_handle_t server, int sockfd)
    {
        void *memory = heap_caps_malloc_prefer(sizeof(BodyCapture), 2, MALLOC_CAP_SPIRAM,
                                               MALLOC_CAP_DEFAULT);
        if (!memory)
            return;
        auto *capture = new (memory) BodyCapture;
        capture->restart();

        httpd_sess_set_transport_ctx(server, sockfd, capture, heap_caps_free);
        httpd_sess_set_recv_override(server, sockfd, capture_recv);
        httpd_sess_set_send_override(server, sockfd, capture_send);
    }

    bool body_capture_continue_sent(httpd_req_t *req)
    {
        BodyCapture *capture = capture_of(req);
        return capture && capture->continue_sent;
    }

    namespace
    {
        // httpd_recv() hands out the bytes read ahead before it calls the recv override, which
        // must give it nothing more
        void drop_read_ahead(httpd_req_t *req)
        {
            char dropped[32];
            while (httpd_recv(req, dropped, sizeof(dropped)) > 0)
                ;
        }
    }

    void body_capture_drop_read_ahead(httpd_req_t *req)
    {
        BodyCapture *capture = capture_of(req);
        if (!capture)
            return;
        capture->dropping = true;
        drop_read_ahead(req);
        capture->dropping = false;
    }

    void body_capture_end_input(httpd_req_t *req)
    {
        httpd_sess_set_recv_override(req->handle, httpd_req_to_sockfd(req), ended_recv);
        drop_read_ahead(req);
    }

    std::optional<std::string_view> body_capture_get(httpd_req_t *req)
    {
        BodyCapture *capture = capture_of(req);
        if (!capture || capture->overflow)
            return std::nullopt;
        size_t end = capture->text().find(HEADERS_END);
        if (end == std::string_view::npos)
            return std::nullopt;
        return capture->text().substr(end + HEADERS_END.size());
    }
}
