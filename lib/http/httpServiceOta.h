#ifndef FUJINET_HTTP_SERVICE_OTA_H
#define FUJINET_HTTP_SERVICE_OTA_H

#if defined(ESP_PLATFORM) && defined(FN_TTGO16_OTA)

#include <esp_http_server.h>

namespace fnHttpOta
{
esp_err_t get_status(httpd_req_t *req);
esp_err_t post_update(httpd_req_t *req);
}

#endif
#endif
