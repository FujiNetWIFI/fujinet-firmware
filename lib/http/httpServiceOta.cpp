#if defined(ESP_PLATFORM) && defined(FN_TTGO16_OTA)

#include "httpServiceOta.h"
#include "fnPassword.h"

#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <esp_log.h>
#include <esp_ota_ops.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string_view>

extern "C"
{
// Retained by the board's linker flags at IDF's fixed custom descriptor offset.
[[gnu::used, gnu::section(".rodata_custom_desc"), gnu::aligned(1)]]
extern const char fn_ttgo16_ota_marker[] = "FujiNet.Adam.TTGO16.OTA1";
}

namespace
{
constexpr char TAG[] = "firmware_update";
constexpr size_t SLOT_SIZE = 5 * 1024 * 1024;
constexpr size_t CHUNK_SIZE = 4096;
constexpr size_t APP_DESC_OFFSET = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);

constexpr size_t MARKER_OFFSET = APP_DESC_OFFSET + sizeof(esp_app_desc_t);
constexpr size_t PREFIX_SIZE = MARKER_OFFSET + sizeof(fn_ttgo16_ota_marker);
static_assert(PREFIX_SIZE <= CHUNK_SIZE);

bool is_ota_slot(const esp_partition_t *partition)
{
    return partition != nullptr && partition->type == ESP_PARTITION_TYPE_APP &&
           (partition->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
            partition->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_1) && partition->size == SLOT_SIZE;
}

struct Slots
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    const esp_partition_t *inactive = esp_ota_get_next_update_partition(nullptr);

    bool available() const
    {
        return is_ota_slot(running) && is_ota_slot(boot) && is_ota_slot(inactive) &&
               running->address != inactive->address;
    }

    bool pending() const { return boot->address != running->address; }
};

esp_err_t send_json(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

esp_err_t reject_upload(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    send_json(req, status, body);
    return ESP_FAIL;
}

bool from_dashboard(httpd_req_t *req)
{
    std::array<char, 128> host{};
    std::array<char, 136> origin{};
    std::array<char, 32> content_type{};
    std::array<char, 4> update_header{};
    if (httpd_req_get_hdr_value_str(req, "Host", host.data(), host.size()) != ESP_OK ||
        httpd_req_get_hdr_value_str(req, "Origin", origin.data(), origin.size()) != ESP_OK ||
        httpd_req_get_hdr_value_str(req, "Content-Type", content_type.data(), content_type.size()) != ESP_OK ||
        httpd_req_get_hdr_value_str(req, "X-FujiNet-OTA", update_header.data(), update_header.size()) != ESP_OK)
        return false;

    constexpr std::string_view scheme = "http://";
    const std::string_view request_origin = origin.data();
    return host[0] != '\0' && request_origin.starts_with(scheme) &&
           request_origin.substr(scheme.size()) == host.data() &&
           std::string_view(content_type.data()) == "application/octet-stream" &&
           std::string_view(update_header.data()) == "1";
}

esp_err_t receive_exact(httpd_req_t *req, uint8_t *buffer, size_t count)
{
    while (count != 0)
    {
        const int received = httpd_req_recv(req, reinterpret_cast<char *>(buffer), count);
        if (received <= 0)
            return ESP_FAIL;
        buffer += received;
        count -= static_cast<size_t>(received);
    }
    return ESP_OK;
}

bool is_ttgo_image(const uint8_t *prefix)
{
    uint32_t app_magic = 0;
    std::memcpy(&app_magic, prefix + APP_DESC_OFFSET, sizeof(app_magic));
    return prefix[0] == ESP_IMAGE_HEADER_MAGIC && app_magic == ESP_APP_DESC_MAGIC_WORD &&
           std::memcmp(prefix + MARKER_OFFSET, fn_ttgo16_ota_marker, sizeof(fn_ttgo16_ota_marker)) == 0;
}

enum class Transfer { Complete, Interrupted, WriteFailed };

Transfer write_image(httpd_req_t *req, esp_ota_handle_t handle, uint8_t *buffer)
{
    if (esp_ota_write(handle, buffer, PREFIX_SIZE) != ESP_OK)
        return Transfer::WriteFailed;

    size_t remaining = req->content_len - PREFIX_SIZE;
    while (remaining != 0)
    {
        const size_t chunk = std::min(remaining, CHUNK_SIZE);
        if (receive_exact(req, buffer, chunk) != ESP_OK)
            return Transfer::Interrupted;
        if (esp_ota_write(handle, buffer, chunk) != ESP_OK)
            return Transfer::WriteFailed;
        remaining -= chunk;
    }
    return Transfer::Complete;
}
} // namespace

namespace fnHttpOta
{
esp_err_t get_status(httpd_req_t *req)
{
    const Slots slots;
    if (!slots.available())
        return send_json(req, "503 Service Unavailable", R"({"error":"The 16 MB USB installation is required before Wi-Fi updates."})");

    std::array<char, 176> body{};
    std::snprintf(body.data(), body.size(),
                  R"({"passwordSet":%s,"pending":%s,"maxBytes":%zu,"activeSlot":"%s","bootSlot":"%s"})",
                  fnPassword.is_set() ? "true" : "false", slots.pending() ? "true" : "false", SLOT_SIZE,
                  slots.running->label, slots.boot->label);
    return send_json(req, "200 OK", body.data());
}

esp_err_t post_update(httpd_req_t *req)
{
    // The HTTP dispatch trampoline already checks the dashboard session.
    if (!fnPassword.is_set())
        return reject_upload(req, "403 Forbidden", R"({"error":"Set a device password before uploading firmware."})");
    if (!from_dashboard(req))
        return reject_upload(req, "403 Forbidden", R"({"error":"Start the update from this FujiNet dashboard."})");

    const Slots slots;
    if (!slots.available())
        return reject_upload(req, "503 Service Unavailable", R"({"error":"The 16 MB USB installation is required before Wi-Fi updates."})");
    if (slots.pending())
        return reject_upload(req, "409 Conflict", R"({"error":"Restart to apply the staged update first."})");
    if (req->content_len < PREFIX_SIZE || req->content_len > SLOT_SIZE)
        return reject_upload(req, "413 Payload Too Large", R"({"error":"Select the 16 MB TTGO firmware update file (up to 5 MiB)."})");

    std::unique_ptr<uint8_t[]> buffer(new (std::nothrow) uint8_t[CHUNK_SIZE]);
    if (!buffer)
        return reject_upload(req, "503 Service Unavailable", R"({"error":"FujiNet has insufficient free memory for an update right now."})");
    if (receive_exact(req, buffer.get(), PREFIX_SIZE) != ESP_OK)
        return reject_upload(req, "400 Bad Request", R"({"error":"The firmware upload was interrupted."})");
    if (!is_ttgo_image(buffer.get()))
        return reject_upload(req, "400 Bad Request", R"({"error":"Select a FujiNet update for the original 16 MB TTGO."})");

    esp_ota_handle_t handle = 0;
    esp_err_t error = esp_ota_begin(slots.inactive, OTA_WITH_SEQUENTIAL_WRITES, &handle);
    if (error != ESP_OK)
    {
        ESP_LOGW(TAG, "Could not open update slot (%s)", esp_err_to_name(error));
        return reject_upload(req, "500 Internal Server Error", R"({"error":"FujiNet could not open the spare firmware slot."})");
    }

    const Transfer result = write_image(req, handle, buffer.get());
    if (result != Transfer::Complete)
    {
        esp_ota_abort(handle);
        if (result == Transfer::Interrupted)
            return reject_upload(req, "400 Bad Request", R"({"error":"The firmware upload was interrupted."})");
        return reject_upload(req, "500 Internal Server Error", R"({"error":"FujiNet could not write the update."})");
    }
    error = esp_ota_end(handle);
    if (error != ESP_OK)
    {
        ESP_LOGW(TAG, "Firmware validation failed (%s)", esp_err_to_name(error));
        return reject_upload(req, "400 Bad Request", R"({"error":"The uploaded firmware failed validation."})");
    }
    error = esp_ota_set_boot_partition(slots.inactive);
    if (error != ESP_OK)
    {
        ESP_LOGW(TAG, "Could not select update slot (%s)", esp_err_to_name(error));
        return reject_upload(req, "500 Internal Server Error", R"({"error":"FujiNet could not select the new firmware for boot."})");
    }

    ESP_LOGI(TAG, "Verified firmware in %s, waiting for restart", slots.inactive->label);
    return send_json(req, "200 OK", R"({"pending":true,"message":"Firmware verified. Restart FujiNet to apply it."})");
}
} // namespace fnHttpOta

#endif
