// Fake esp_http_server: routes registered by the WebDAV code are matched the
// way ESP-IDF matches them, and each request runs against an Exchange.
#include "fake_httpd.h"
#include <body_capture.h>
#include <http/httpService.h>
#include <lwip/sockets.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct Route
{
    std::string uri;
    http_method method;
    esp_err_t (*handler)(httpd_req_t *);
    void *ctx;
};
static std::vector<Route> routes;

static std::string lower(std::string s)
{
    for (auto &c : s)
        c = (char)std::tolower((unsigned char)c);
    return s;
}

// Same rules as ESP-IDF's httpd_uri_match_wildcard(): a trailing '*' matches
// any rest, and '?' before it makes the preceding character optional.
static bool uri_match(const std::string &tpl, const std::string &uri)
{
    size_t tpl_len = tpl.size();
    bool asterisk = tpl_len && tpl[tpl_len - 1] == '*';
    if (asterisk)
        tpl_len--;
    bool quest = tpl_len && tpl[tpl_len - 1] == '?';
    if (quest)
        tpl_len--;
    std::string base = tpl.substr(0, tpl_len);
    std::string path = uri.substr(0, uri.find('?'));
    if (!asterisk && !quest)
        return path == base;
    if (quest && path.size() + 1 == tpl_len && path == base.substr(0, tpl_len - 1))
        return true;
    if (path.compare(0, tpl_len, base) != 0 || path.size() < tpl_len)
        return false;
    return asterisk || path.size() == tpl_len;
}

esp_err_t httpd_register_uri_handler(httpd_handle_t, const httpd_uri_t *u)
{
    for (auto &r : routes)
        if (r.uri == u->uri && r.method == u->method)
            return ESP_FAIL;
    routes.push_back({u->uri, u->method, u->handler, u->user_ctx});
    return ESP_OK;
}

static Exchange &ex(httpd_req_t *r) { return *(Exchange *)r->aux; }

// The open connection. Bytes wait in `in` until the server reads them.
struct Connection
{
    ~Connection()
    {
        if (free_ctx)
            free_ctx(ctx);
    }

    void *ctx = nullptr;
    httpd_free_ctx_fn_t free_ctx = nullptr;
    httpd_recv_func_t recv = nullptr;
    httpd_send_func_t send = nullptr;
    std::string in;
    std::string out;
    std::string rest;
    std::atomic<bool> shut = false;
    std::string pending; // read by the server, not yet by the handler
};
static std::mutex mutex; // guards the two below
static std::condition_variable completed;
static std::map<int, std::unique_ptr<Connection>> connections;

static Connection *connection(int sockfd)
{
    std::lock_guard<std::mutex> guard(mutex);
    return connections[sockfd].get();
}

static void close_connection(int sockfd)
{
    std::lock_guard<std::mutex> guard(mutex);
    connections.erase(sockfd);
}

int fake_lwip::shutdown(int sockfd, int)
{
    connection(sockfd)->shut = true;
    return 0;
}

extern "C" int httpd_default_recv(httpd_handle_t, int sockfd, char *buf, size_t len, int)
{
    Connection *conn = connection(sockfd);
    if (conn->shut)
        return 0;
    if (conn->in.empty())
        return HTTPD_SOCK_ERR_TIMEOUT;
    size_t n = conn->in.copy(buf, len);
    conn->in.erase(0, n);
    return (int)n;
}

extern "C" int httpd_default_send(httpd_handle_t, int sockfd, const char *buf, size_t len, int)
{
    Connection *conn = connection(sockfd);
    if (conn->shut)
        return -1;
    conn->out.append(buf, len);
    if (std::string(buf, len).find("HTTP/1.1 100") != 0)
    {
        conn->in += conn->rest;
        conn->rest.clear();
    }
    return (int)len;
}

extern "C" int httpd_recv(httpd_req_t *req, char *buf, size_t len)
{
    Connection *conn = connection(ex(req).sockfd);
    int taken = static_cast<int>(conn->pending.copy(buf, len));
    conn->pending.erase(0, taken);
    if (static_cast<size_t>(taken) == len)
        return taken;
    int received = conn->recv(nullptr, ex(req).sockfd, buf + taken, len - taken, 0);
    if (received < 0)
        return taken ? taken : received;
    return taken + received;
}

int httpd_req_to_sockfd(httpd_req_t *req) { return ex(req).sockfd; }
void *httpd_sess_get_transport_ctx(httpd_handle_t, int sockfd)
{
    return connection(sockfd)->ctx;
}
void httpd_sess_set_transport_ctx(httpd_handle_t, int sockfd, void *ctx,
                                  httpd_free_ctx_fn_t free_fn)
{
    Connection *conn = connection(sockfd);
    conn->ctx = ctx;
    conn->free_ctx = free_fn;
}
esp_err_t httpd_sess_set_recv_override(httpd_handle_t, int sockfd, httpd_recv_func_t fn)
{
    connection(sockfd)->recv = fn;
    return ESP_OK;
}
esp_err_t httpd_sess_set_send_override(httpd_handle_t, int sockfd, httpd_send_func_t fn)
{
    connection(sockfd)->send = fn;
    return ESP_OK;
}

static bool starts_continue(const std::string &out)
{
    return out.compare(0, 12, "HTTP/1.1 100") == 0;
}

static void parse_response(Exchange &e)
{
    std::string &out = connection(e.sockfd)->out;
    while (starts_continue(out))
    {
        out.erase(0, out.find("\r\n\r\n") + 4);
        e.continues++;
    }
    if (out.empty())
        return;
    size_t end = out.find("\r\n\r\n");
    std::string headers = out.substr(0, end);
    std::string body = out.substr(end + 4);
    out.clear();
    e.status = headers.substr(9, headers.find("\r\n") - 9);
    for (size_t at = headers.find("\r\n"); at != std::string::npos;)
    {
        size_t next = headers.find("\r\n", at + 2);
        std::string line = headers.substr(at + 2, next == std::string::npos ? next : next - at - 2);
        size_t colon = line.find(": ");
        e.resp_headers[lower(line.substr(0, colon))] = line.substr(colon + 2);
        at = next;
    }
    if (!e.resp_headers.count("transfer-encoding"))
    {
        e.resp_body = body;
        return;
    }
    for (size_t at = 0; at < body.size();)
    {
        size_t eol = body.find("\r\n", at);
        size_t size = strtoul(body.c_str() + at, nullptr, 16);
        e.resp_body += body.substr(eol + 2, size);
        at = eol + 2 + size + 2;
    }
}

size_t httpd_req_get_hdr_value_len(httpd_req_t *r, const char *field)
{
    auto it = ex(r).req_headers.find(lower(field));
    return it == ex(r).req_headers.end() ? 0 : it->second.size();
}

esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *r, const char *field, char *val,
                                      size_t val_size)
{
    auto it = ex(r).req_headers.find(lower(field));
    if (it == ex(r).req_headers.end() || val_size == 0)
        return ESP_FAIL;
    snprintf(val, val_size, "%s", it->second.c_str());
    return it->second.size() < val_size ? ESP_OK : ESP_FAIL;
}

int httpd_req_recv(httpd_req_t *r, char *buf, size_t buf_len)
{
    Exchange &e = ex(r);
    if (auto on_body = std::exchange(e.on_body, nullptr))
        on_body();
    if (connection(e.sockfd)->shut)
        return 0;
    // http_parser takes a chunked body apart itself, so there is nothing to read
    if (r->content_len == 0)
        return 0;
    size_t n = std::min(buf_len, e.req_body.size() - e.req_pos);
    memcpy(buf, e.req_body.data() + e.req_pos, n);
    e.req_pos += n;
    return (int)n;
}

esp_err_t httpd_resp_set_status(httpd_req_t *r, const char *status)
{
    if (status)
        ex(r).status = status;
    return ESP_OK;
}

esp_err_t httpd_resp_set_type(httpd_req_t *r, const char *type)
{
    ex(r).resp_headers["content-type"] = type;
    return ESP_OK;
}

esp_err_t httpd_resp_set_hdr(httpd_req_t *r, const char *field, const char *value)
{
    ex(r).resp_headers[lower(field)] = value;
    return ESP_OK;
}

esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t len)
{
    if (buf && len == HTTPD_RESP_USE_STRLEN)
        len = (ssize_t)strlen(buf);
    if (buf && len > 0)
        ex(r).resp_body.append(buf, (size_t)len);
    httpd_send(r, "", 0);
    ex(r).responded = true;
    return ESP_OK;
}

esp_err_t httpd_resp_send_chunk(httpd_req_t *r, const char *buf, ssize_t len)
{
    return httpd_resp_send(r, buf, len);
}

esp_err_t httpd_resp_sendstr(httpd_req_t *r, const char *str)
{
    return httpd_resp_send(r, str, HTTPD_RESP_USE_STRLEN);
}

int httpd_send(httpd_req_t *req, const char *buf, size_t len)
{
    int sockfd = ex(req).sockfd;
    Connection *conn = connection(sockfd);
    if (send_failing && --send_failing == 0)
        return HTTPD_SOCK_ERR_TIMEOUT;
    return conn->send ? conn->send(nullptr, sockfd, buf, len, 0)
                      : httpd_default_send(nullptr, sockfd, buf, len, 0);
}

void fnHttpService::return_http_error(httpd_req_t *req, _fnwserr err)
{
    httpd_resp_set_status(req, (std::to_string((int)err) + " (error page)").c_str());
    httpd_resp_sendstr(req, "error page");
}

static size_t content_length(Exchange &e)
{
    auto it = e.req_headers.find("content-length");
    return it == e.req_headers.end() ? e.req_body.size() : strtoul(it->second.c_str(), nullptr, 10);
}

// Sends the request and reads it the way the server does: in small blocks, until
// the first body byte has arrived.
static void read_head(http_method method, const std::string &uri, Exchange &e, bool chunked)
{
    if (!connection(e.sockfd))
    {
        {
            std::lock_guard<std::mutex> guard(mutex);
            connections[e.sockfd] = std::make_unique<Connection>();
        }
        WebDav::body_capture_install(nullptr, e.sockfd);
    }
    Connection *conn = connection(e.sockfd);
    e.stale = !conn->pending.empty();
    std::string head = std::to_string(method) + " " + uri + " HTTP/1.1\r\n";
    for (auto &h : e.req_headers)
        head += h.first + ": " + h.second + "\r\n";
    head += "\r\n";
    conn->in = head + (chunked ? e.req_body : "");
    conn->rest = e.req_rest;
    size_t wanted = head.size() + (chunked ? 1 : 0);
    char block[128];
    size_t got = 0;
    while (got < wanted)
        got += conn->recv(nullptr, e.sockfd, block, sizeof(block), 0);
    if (chunked)
        conn->pending = (head + e.req_body).substr(head.size(), got - head.size());
}

esp_err_t httpd_req_async_handler_begin(httpd_req_t *req, httpd_req_t **out)
{
    *out = new httpd_req_t(*req);
    ex(req).background = ex(req).running = true;
    req->content_len = 0;
    return ESP_OK;
}

esp_err_t httpd_req_async_handler_complete(httpd_req_t *req)
{
    // Whether the server has noticed a socket it can't read any more
    ex(req).closed = connection(ex(req).sockfd)->shut;
    std::lock_guard<std::mutex> guard(mutex);
    ex(req).running = false;
    delete req;
    return ESP_OK;
}

esp_err_t httpd_queue_work(httpd_handle_t, httpd_work_fn_t work, void *arg)
{
    work(arg);
    {
        // The server only looks at a connection again once something wakes it
        std::lock_guard<std::mutex> guard(mutex);
        completed.notify_all();
    }
    // It may serve the next request before the caller goes on
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return ESP_OK;
}

void start_request(http_method method, const std::string &uri, Exchange &exchange)
{
    exchange.status = "404 Not Found";
    for (auto &route : routes)
    {
        if (!uri_match(route.uri, uri))
            continue;
        exchange.status = "405 Method Not Allowed";
        if (route.method != method)
            continue;
        exchange.status = "200 OK";
        exchange.routed = true;
        httpd_req_t req{};
        req.method = method;
        snprintf(req.uri, sizeof(req.uri), "%s", uri.c_str());
        bool chunked = exchange.req_headers.count("transfer-encoding");
        req.content_len = chunked ? 0 : content_length(exchange);
        req.aux = &exchange;
        req.user_ctx = route.ctx;
        read_head(method, uri, exchange, chunked);
        exchange.continue_early = starts_continue(connection(exchange.sockfd)->out);
        bool failed = route.handler(&req) != ESP_OK;
        if (!exchange.background)
            exchange.closed = failed;
        return;
    }
}

int finish_request(Exchange &exchange)
{
    if (!exchange.routed)
        return atoi(exchange.status.c_str());
    {
        std::unique_lock<std::mutex> guard(mutex);
        completed.wait(guard, [&] { return !exchange.running; });
    }
    Connection *conn = connection(exchange.sockfd);
    exchange.responded |= conn->out.size() > 0;
    parse_response(exchange);
    exchange.reset = exchange.closed && !conn->in.empty();
    if (exchange.closed)
        close_connection(exchange.sockfd);
    return exchange.responded ? atoi(exchange.status.c_str()) : -1;
}

int request(http_method method, const std::string &uri, Exchange &exchange)
{
    start_request(method, uri, exchange);
    return finish_request(exchange);
}
