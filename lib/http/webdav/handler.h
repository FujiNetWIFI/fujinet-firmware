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
#ifndef MIN_CONFIG

#include <memory>

#include <esp_http_server.h>

#include "webdav_server.h"

esp_err_t webdav_handler(httpd_req_t *req);
// The result serves the requests, so it must outlive the web server. Call its transfers.stop()
// before httpd_stop(), which does not wait for transfers in the background.
std::unique_ptr<WebDav::Server> webdav_register(httpd_handle_t server, const char *root_uri = "/",
                                                const char *root_path = "/");

#endif // MIN_CONFIG
