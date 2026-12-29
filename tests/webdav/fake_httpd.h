// One HTTP exchange through the fake esp_http_server.
#pragma once
#include <esp_http_server.h>
#include <map>
#include <string>

struct Exchange
{
    std::map<std::string, std::string> req_headers; // lower-case field names
    std::string req_body;    // chunk framing included if the headers say chunked
    size_t req_pos = 0;
    std::string req_rest;    // arrives once the response has gone out
    std::string status = "200 OK";
    int continues = 0;       // "100 Continue" responses sent
    bool continue_early = false; // one was sent before the body arrived
    bool reset = false;      // it closes with bytes unread, the client can lose the response
    bool stale = false;      // it was read after bytes left over from the request before
    bool closed = false;     // the server closes the connection after the response
    std::map<std::string, std::string> resp_headers;
    std::string resp_body;
};

// Which of the next sends fails, 1 is the first. The ones after it work again.
inline int send_failing = 0;

// Dispatches like esp_http_server: no route for the URI is 404, a route for the
// URI but not this method is 405. Requests share one connection until the server
// closes it. Returns the numeric status, or -1 when no response was sent.
int request(http_method method, const std::string &uri, Exchange &e);
