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

#include "../../include/global_types.h"
#include "BackgroundJob.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>

#include <esp_http_server.h>

namespace WebDav
{
    // Serves one big transfer at a time in the background, so the server's own task can answer
    // other requests meanwhile
    class TransferWorker
    {
    public:
        struct Transfer
        {
            httpd_req_t *req;
            std::string path; // of the file it moves
            bool writes;      // to that file
        };
        using ServeFunction = esp_err_t (*)(httpd_req_t *);

        // On success the transfer is no longer the caller's: serve gets a copy of its request.
        // Error when one is running already or memory is short; then nothing has changed.
        success_is_true start(const Transfer &transfer, ServeFunction serve);

        // The transfer that is running, if any
        std::optional<Transfer> current();
        void waitUntilIdle();

        // Breaks off a running transfer and refuses new ones. httpd_stop() does not wait for
        // them, so it must come after this.
        void stop();
        void allow();

    private:
        void run(ServeFunction serve);
        void finish(httpd_req_t *req, esp_err_t result);

        std::mutex _mutex;
        std::condition_variable _idle;
        std::optional<Transfer> _current;
        int _sockfd = -1; // while _current may use it
        bool _stopping = false;
        BackgroundJob _job{"webdav"};
    };
}
