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

#ifndef MIN_CONFIG

#include "transfer_worker.h"
#include "body_capture.h"

#include "../../include/debug.h"

#include <esp_heap_caps.h>
#include <lwip/sockets.h>

namespace WebDav
{
    namespace
    {
        // The task's stack only fits in internal RAM, which the SD card and the network need too
        constexpr size_t MIN_FREE = 16384;
        constexpr size_t MIN_LARGEST_BLOCK = 11264;

        success_is_true memorySuffices()
        {
            constexpr uint32_t INTERNAL = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
            RETURN_SUCCESS_IF(heap_caps_get_free_size(INTERNAL) >= MIN_FREE
                              && heap_caps_get_largest_free_block(INTERNAL) >= MIN_LARGEST_BLOCK);
        }
    }

    success_is_true TransferWorker::start(const Transfer &transfer, ServeFunction serve)
    {
        std::unique_lock<std::mutex> guard(_mutex);
        // One without a socket is over and only gives its connection back, where the client may
        // have sent this request already
        _idle.wait(guard, [this] { return !_current || _sockfd >= 0; });
        if (_stopping || _current)
            RETURN_ERROR_AS_FALSE();
        // The last transfer is over, but its task may still be ending
        _job.join();
        if (memorySuffices().is_error())
            RETURN_ERROR_AS_FALSE();

        // The task comes first: once the request is copied, only the copy can read its body.
        // run() waits for _mutex.
        if (_job.start([this, serve] { run(serve); }).is_error())
            RETURN_ERROR_AS_FALSE();
        httpd_req_t *copy = nullptr;
        if (httpd_req_async_handler_begin(transfer.req, &copy) == ESP_OK)
        {
            _current = {copy, transfer.path, transfer.writes};
            _sockfd = httpd_req_to_sockfd(copy);
            RETURN_SUCCESS_AS_TRUE();
        }
        guard.unlock();
        _job.join();
        RETURN_ERROR_AS_FALSE();
    }

    std::optional<TransferWorker::Transfer> TransferWorker::current()
    {
        std::lock_guard<std::mutex> guard(_mutex);
        return _current;
    }

    void TransferWorker::waitUntilIdle()
    {
        std::unique_lock<std::mutex> guard(_mutex);
        _idle.wait(guard, [this] { return !_current; });
    }

    void TransferWorker::stop()
    {
        std::unique_lock<std::mutex> guard(_mutex);
        _stopping = true;
        if (_sockfd >= 0 && shutdown(_sockfd, SHUT_RDWR) != 0)
            Debug_printv("shutdown failed, waiting for the transfer to end");
        _idle.wait(guard, [this] { return !_current; });
    }

    void TransferWorker::allow()
    {
        std::lock_guard<std::mutex> guard(_mutex);
        _stopping = false;
    }

    void TransferWorker::run(ServeFunction serve)
    {
        auto transfer = current();
        if (!transfer)
            return;
        finish(transfer->req, serve(transfer->req));

        std::lock_guard<std::mutex> guard(_mutex);
        _current.reset();
        _idle.notify_all();
    }

    void TransferWorker::finish(httpd_req_t *req, esp_err_t result)
    {
        {
            // The server may give the socket's number to another connection after this
            std::lock_guard<std::mutex> guard(_mutex);
            _sockfd = -1;
        }
        if (result != ESP_OK)
        {
            // The server closes the connection when it next reads from it. An error only says
            // that it is closed already.
            body_capture_end_input(req);
            shutdown(httpd_req_to_sockfd(req), SHUT_RD);
        }

        httpd_handle_t server = req->handle;
        if (httpd_req_async_handler_complete(req) != ESP_OK)
            Debug_printv("could not hand the connection back");
        // The server is waiting on its other connections and has to look at this one again
        if (httpd_queue_work(server, [](void *) {}, nullptr) != ESP_OK)
            Debug_printv("could not wake the server");
    }
}

#endif // MIN_CONFIG
