// Fake esp_http_server: routes registered by the WebDAV code are matched the
// way ESP-IDF matches them, and each request runs against an Exchange.
#include "fake_httpd.h"
#include <body_capture.h>
#include <http/httpService.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>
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
    void *ctx = nullptr;
    httpd_free_ctx_fn_t free_ctx = nullptr;
    httpd_recv_func_t recv = nullptr;
    httpd_send_func_t send = nullptr;
    std::string in;
    std::string out;
    std::string rest;
    std::string pending; // read by the server, not yet by the handler
};
static Connection *conn;

static void close_connection()
{
    if (conn && conn->free_ctx)
        conn->free_ctx(conn->ctx);
    delete conn;
    conn = nullptr;
}

extern "C" int httpd_default_recv(httpd_handle_t, int, char *buf, size_t len, int)
{
    if (conn->in.empty())
        return HTTPD_SOCK_ERR_TIMEOUT;
    size_t n = conn->in.copy(buf, len);
    conn->in.erase(0, n);
    return (int)n;
}

extern "C" int httpd_default_send(httpd_handle_t, int, const char *buf, size_t len, int)
{
    conn->out.append(buf, len);
    if (std::string(buf, len).find("HTTP/1.1 100") != 0)
    {
        conn->in += conn->rest;
        conn->rest.clear();
    }
    return (int)len;
}

extern "C" int httpd_recv(httpd_req_t *, char *buf, size_t len)
{
    int taken = static_cast<int>(conn->pending.copy(buf, len));
    conn->pending.erase(0, taken);
    if (static_cast<size_t>(taken) == len)
        return taken;
    int received = conn->recv(nullptr, 3, buf + taken, len - taken, 0);
    if (received < 0)
        return taken ? taken : received;
    return taken + received;
}

int httpd_req_to_sockfd(httpd_req_t *) { return 3; }
void *httpd_sess_get_transport_ctx(httpd_handle_t, int) { return conn->ctx; }
void httpd_sess_set_transport_ctx(httpd_handle_t, int, void *ctx, httpd_free_ctx_fn_t free_fn)
{
    conn->ctx = ctx;
    conn->free_ctx = free_fn;
}
esp_err_t httpd_sess_set_recv_override(httpd_handle_t, int, httpd_recv_func_t fn)
{
    conn->recv = fn;
    return ESP_OK;
}
esp_err_t httpd_sess_set_send_override(httpd_handle_t, int, httpd_send_func_t fn)
{
    conn->send = fn;
    return ESP_OK;
}

static bool starts_continue(const std::string &out)
{
    return out.compare(0, 12, "HTTP/1.1 100") == 0;
}

static void parse_response(Exchange &e)
{
    std::string &out = conn->out;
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

static bool responded;

esp_err_t httpd_resp_send(httpd_req_t *r, const char *buf, ssize_t len)
{
    if (buf && len == HTTPD_RESP_USE_STRLEN)
        len = (ssize_t)strlen(buf);
    if (buf && len > 0)
        ex(r).resp_body.append(buf, (size_t)len);
    httpd_send(r, "", 0);
    responded = true;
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

int httpd_send(httpd_req_t *, const char *buf, size_t len)
{
    if (send_failing && --send_failing == 0)
        return HTTPD_SOCK_ERR_TIMEOUT;
    return conn->send ? conn->send(nullptr, 3, buf, len, 0)
                      : httpd_default_send(nullptr, 3, buf, len, 0);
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
    if (!conn)
    {
        conn = new Connection;
        WebDav::body_capture_install(nullptr, 3);
    }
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
        got += conn->recv(nullptr, 3, block, sizeof(block), 0);
    if (chunked)
        conn->pending = (head + e.req_body).substr(head.size(), got - head.size());
}

int request(http_method method, const std::string &uri, Exchange &e)
{
    bool uri_known = false;
    for (auto &r : routes)
    {
        if (!uri_match(r.uri, uri))
            continue;
        uri_known = true;
        if (r.method != method)
            continue;
        httpd_req_t req{};
        req.method = method;
        snprintf(req.uri, sizeof(req.uri), "%s", uri.c_str());
        bool chunked = e.req_headers.count("transfer-encoding");
        req.content_len = chunked ? 0 : content_length(e);
        req.aux = &e;
        req.user_ctx = r.ctx;
        read_head(method, uri, e, chunked);
        e.continue_early = starts_continue(conn->out);
        responded = false;
        e.closed = r.handler(&req) != ESP_OK;
        responded |= conn->out.size() > 0;
        parse_response(e);
        e.reset = e.closed && !conn->in.empty();
        if (e.closed)
            close_connection();
        return responded ? atoi(e.status.c_str()) : -1;
    }
    e.status = uri_known ? "405 Method Not Allowed" : "404 Not Found";
    return atoi(e.status.c_str());
}
