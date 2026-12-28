#include "api.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "cJSON.h"
#include "config_store.hpp"
#include "esp_app_desc.h"
#include "esp_timer.h"
#include "network.hpp"
#include "radio.hpp"

namespace web {
namespace {

constexpr size_t kMaxBody = 24576;   /* room for every user */

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
using Handler = esp_err_t (*)(httpd_req_t *);

/* Every API request passes through here, so this is where HTTP basic auth
 * goes. Until then, anyone who can reach the device can use the API. */
bool authorize(httpd_req_t *)
{
    return true;
}

template <Handler handler>
esp_err_t protect(httpd_req_t *req)
{
    if (!authorize(req)) {
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"OHR100\"");
        return send_error(req, "401 Unauthorized", "Authentication required");
    }
    return handler(req);
}

esp_err_t send_json(httpd_req_t *req, std::string_view text)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, text.data(), text.size());
}

esp_err_t send_json(httpd_req_t *req, const cJSON *json)
{
    const std::unique_ptr<char, decltype(&cJSON_free)> text(cJSON_PrintUnformatted(json),
                                                            cJSON_free);
    return text ? send_json(req, text.get()) : ESP_ERR_NO_MEM;
}

esp_err_t get_status(httpd_req_t *req)
{
    const net::Status status = net::status();
    const Json root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(root.get(), "version", esp_app_get_description()->version);
    cJSON_AddNumberToObject(root.get(), "uptime_s", esp_timer_get_time() / 1000000);
    cJSON *ap = cJSON_AddObjectToObject(root.get(), "ap");
    cJSON_AddStringToObject(ap, "ssid", status.ap_ssid.c_str());
    cJSON_AddBoolToObject(ap, "on", status.ap_on);
    cJSON *network = cJSON_AddObjectToObject(root.get(), "network");
    cJSON_AddBoolToObject(network, "connected", !status.ip.empty());
    cJSON_AddStringToObject(network, "ip", status.ip.c_str());
    return send_json(req, root.get());
}

esp_err_t get_wifi_scan(httpd_req_t *req)
{
    std::vector<std::string> networks;
    const esp_err_t err = net::radio::scan_networks(networks);
    if (err != ESP_OK) {
        return send_error(req, "500 Internal Server Error", esp_err_to_name(err));
    }

    const Json root(cJSON_CreateObject(), cJSON_Delete);
    cJSON *items = cJSON_AddArrayToObject(root.get(), "networks");
    for (const std::string &ssid : networks) {
        cJSON_AddItemToArray(items, cJSON_CreateString(ssid.c_str()));
    }
    return send_json(req, root.get());
}

/* Includes passwords. TODO: require authentication before real use. */
esp_err_t send_config(httpd_req_t *req, std::optional<std::string_view> module)
{
    const auto json = cfg::store().export_json(module);
    if (!json) {
        const bool missing = json.error().code == ESP_ERR_NOT_FOUND;
        return send_error(req, missing ? "404 Not Found" : "500 Internal Server Error",
                          json.error().message.c_str());
    }
    return send_json(req, *json);
}

esp_err_t get_config(httpd_req_t *req)
{
    return send_config(req, std::nullopt);
}

esp_err_t get_module(httpd_req_t *req)
{
    std::string_view name = req->uri;
    name.remove_prefix(std::string_view("/api/v1/config/").size());
    return send_config(req, name.substr(0, name.find('?')));
}

esp_err_t patch_config(httpd_req_t *req)
{
    /* A web page on another site cannot send this without a CORS preflight,
     * which we never approve. */
    char type[64] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    if (!std::string_view(type).starts_with("application/json")) {
        return send_error(req, "415 Unsupported Media Type",
                          "Content-Type must be application/json");
    }
    if (req->content_len > kMaxBody) {
        /* The server discards the unread body, so the client gets this reply. */
        return send_error(req, "413 Content Too Large", "Request too large");
    }

    std::string body(req->content_len, '\0');
    size_t received = 0;
    while (received < body.size()) {
        const int n = httpd_req_recv(req, body.data() + received, body.size() - received);
        if (n <= 0) {
            return ESP_FAIL;
        }
        received += n;
    }
    if (body.find('\0') != std::string::npos) {
        return send_error(req, "400 Bad Request", "Not a valid JSON object");
    }

    const auto result = cfg::store().import_json(body);
    if (!result) {
        const esp_err_t code = result.error().code;
        const bool bad_request = code == ESP_ERR_INVALID_ARG || code == ESP_ERR_NOT_FOUND;
        return send_error(req, bad_request ? "400 Bad Request" : "500 Internal Server Error",
                          result.error().message.c_str());
    }
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, nullptr, 0);
}

}  // namespace

esp_err_t send_error(httpd_req_t *req, const char *status, const char *message)
{
    const Json root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddStringToObject(root.get(), "error", message);
    httpd_resp_set_status(req, status);
    return send_json(req, root.get());
}

esp_err_t register_api(httpd_handle_t server)
{
    const httpd_uri_t routes[] = {
        {.uri = "/api/v1/status", .method = HTTP_GET,
         .handler = protect<get_status>, .user_ctx = nullptr},
        {.uri = "/api/v1/wifi/scan", .method = HTTP_GET,
         .handler = protect<get_wifi_scan>, .user_ctx = nullptr},
        {.uri = "/api/v1/config", .method = HTTP_GET,
         .handler = protect<get_config>, .user_ctx = nullptr},
        {.uri = "/api/v1/config", .method = HTTP_PATCH,
         .handler = protect<patch_config>, .user_ctx = nullptr},
        {.uri = "/api/v1/config/*", .method = HTTP_GET,
         .handler = protect<get_module>, .user_ctx = nullptr},
    };
    for (const httpd_uri_t &route : routes) {
        const esp_err_t err = httpd_register_uri_handler(server, &route);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

}  // namespace web
