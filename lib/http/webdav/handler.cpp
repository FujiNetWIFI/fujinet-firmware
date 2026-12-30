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

#ifndef MIN_CONFIG
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"

#include "handler.h"
#include "../httpService.h"

#include "../../../include/debug.h"

#include "webdav_server.h"
#include "webdav_methods.h"
#include "request.h"
#include "response.h"

#include "../../config/fnPassword.h"
#include "../fnSession.h"

#include <sys/stat.h>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#define WEBDAV_AUTH_REALM "Basic realm=\"FujiNet\", charset=\"UTF-8\""

// Answers a request that may be answered. An error closes the connection.
static esp_err_t serve(httpd_req_t *httpd_req);

// Success when the request is a big transfer that now runs in the background
static success_is_true serve_in_background(httpd_req_t *httpd_req, WebDav::Server &server,
                                           WebDav::Request &req)
{
    bool writes = httpd_req->method == HTTP_PUT;
    if (!writes && httpd_req->method != HTTP_GET)
        RETURN_ERROR_AS_FALSE();

    constexpr size_t MIN_LENGTH = 65536;
    std::string path = server.uriToPath(req.getPath());
    if (path.empty())
        RETURN_ERROR_AS_FALSE();
    struct stat info = {};
    if (!writes && stat(path.c_str(), &info) != 0)
        RETURN_ERROR_AS_FALSE();
    size_t length = writes ? req.announcedLength() : info.st_size;
    if (length < MIN_LENGTH)
        RETURN_ERROR_AS_FALSE();
    return server.transfers.start({httpd_req, path, writes}, serve);
}

esp_err_t webdav_handler(httpd_req_t *httpd_req)
{
    /* WebDAV cannot use the redirect-to-login flow the rest of the web UI uses:
       a DAV client has no browser to render the form. So this handler accepts
       HTTP Basic in addition to the session cookie, and challenges for it. A
       browser pointed at /dav/ still gets in on its existing cookie. */
    if (fnPassword.is_set())
    {
        bool authorized = false;

        size_t hdrlen = httpd_req_get_hdr_value_len(httpd_req, "Cookie");
        if (hdrlen > 0 && hdrlen < 2048)
        {
            std::vector<char> buf(hdrlen + 1);
            if (httpd_req_get_hdr_value_str(httpd_req, "Cookie", buf.data(), buf.size()) == ESP_OK)
            {
                std::string token = fnSession::cookie_value(buf.data(), FN_SESSION_COOKIE);
                authorized = fnPassword.check_session(token);
            }
        }

        if (!authorized)
        {
            hdrlen = httpd_req_get_hdr_value_len(httpd_req, "Authorization");
            if (hdrlen > 0 && hdrlen < 1024)
            {
                std::vector<char> buf(hdrlen + 1);
                if (httpd_req_get_hdr_value_str(httpd_req, "Authorization", buf.data(), buf.size()) == ESP_OK)
                    authorized = fnPassword.check_basic_auth(buf.data());
            }
        }

        if (!authorized)
        {
            httpd_resp_set_status(httpd_req, "401 Unauthorized");
            httpd_resp_set_hdr(httpd_req, "WWW-Authenticate", WEBDAV_AUTH_REALM);
            httpd_resp_sendstr(httpd_req, "");
            return WebDav::Request(httpd_req).connectionReusable() ? ESP_OK : ESP_FAIL;
        }
    }

    auto *server = static_cast<WebDav::Server *>(httpd_req->user_ctx);
    WebDav::Request req(httpd_req);

    // FatFs doesn't keep two tasks from changing the same file
    auto running = server->transfers.current();
    if (running && server->interferes(req, httpd_req->method, running->path, running->writes))
        server->transfers.waitUntilIdle();

    if (serve_in_background(httpd_req, *server, req).is_success())
        return ESP_OK;
    return serve(httpd_req);
}

static esp_err_t serve(httpd_req_t *httpd_req)
{
    WebDav::Server *server = (WebDav::Server *)httpd_req->user_ctx;
    WebDav::Request req(httpd_req);
    WebDav::Response resp(httpd_req);
    int ret;

    Debug_printv("uri[%s]", httpd_req->uri);

    if ( !req.parseRequest() )
    {
        resp.setStatus(400);
        if (resp.closeBody().is_error())
            return ESP_FAIL;
        req.finishBody();
        return req.connectionReusable() ? ESP_OK : ESP_FAIL;
    }

    Debug_printv("%d %s[%s]", httpd_req->method, http_method_str((enum http_method)httpd_req->method), httpd_req->uri);

    switch (httpd_req->method)
    {
    case HTTP_COPY:
        ret = server->doCopy(req, resp);
        break;
    case HTTP_DELETE:
        ret = server->doDelete(req, resp);
        break;
    case HTTP_GET:
        ret = server->doGet(req, resp);
        break;
    case HTTP_HEAD:
        ret = server->doHead(req, resp);
        break;
    case HTTP_LOCK:
        ret = server->doLock(req, resp);
        break;
    case HTTP_MKCOL:
        ret = server->doMkcol(req, resp);
        break;
    case HTTP_MOVE:
        ret = server->doMove(req, resp);
        break;
    case HTTP_OPTIONS:
        ret = server->doOptions(req, resp);
        break;
    case HTTP_PROPFIND:
        ret = server->doPropfind(req, resp);
        break;
    case HTTP_PROPPATCH:
        ret = server->doProppatch(req, resp);
        break;
    case HTTP_PUT:
        ret = server->doPut(req, resp);
        break;
    case HTTP_UNLOCK:
        ret = server->doUnlock(req, resp);
        break;
    default:
        return ESP_ERR_HTTPD_INVALID_REQ;
    }

    // The response broke off, so only closing the connection tells the client
    if (ret < 0)
        return ESP_FAIL;

    if (!resp.isSent())
    {
        if (ret > 399 && ret != 416 && httpd_req->method == HTTP_GET)
        {
            // Browser-facing GET errors get the HTML error page.
            httpd_resp_set_status(httpd_req, WebDav::Response::statusText(ret));
            fnHttpService::return_http_error(httpd_req, (fnHttpService::_fnwserr)ret);
        }
        else
        {
            // WebDAV clients only need the status line. Building the HTML error
            // page costs several flash opens per miss, and bulk transfers hit
            // this path with a PROPFIND 404 for every file before its PUT.
            resp.setStatus(ret);
            if (resp.closeBody().is_error())
                return ESP_FAIL;
        }
    }

    req.finishBody();

    // What is left of the body would be taken for the next request
    return req.connectionReusable() ? ESP_OK : ESP_FAIL;
}

std::unique_ptr<WebDav::Server> webdav_register(httpd_handle_t server, const char *root_uri,
                                                const char *root_path)
{
    auto webDavServer = std::make_unique<WebDav::Server>(root_uri, root_path);

    static std::string dav_uri_pattern;
    if (strlen(root_uri) > 1)
        dav_uri_pattern = std::string(root_uri) + "/*";
    else
        dav_uri_pattern = "/*";

    httpd_uri_t uri_dav = {
        .uri = dav_uri_pattern.c_str(),
        .method = http_method(0),
        .handler = webdav_handler,
        .user_ctx = webDavServer.get(),
        .is_websocket = false
    };

    for (http_method method : WEBDAV_METHODS)
    {
        uri_dav.method = method;
        httpd_register_uri_handler(server, &uri_dav);
    }
    return webDavServer;
}

#endif // MIN_CONFIG
