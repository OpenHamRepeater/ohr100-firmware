#include "web_server.hpp"

#include <cctype>
#include <cstdlib>
#include <optional>
#include <string>

#include "config_store.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "wifi_settings.hpp"

namespace web {
namespace {

constexpr const char *kTag = "web";
constexpr size_t kMaxBody = 511;

#define PAGE_HEAD \
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">" \
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">" \
    "<title>OHR100</title><style>body{font-family:sans-serif;max-width:24em;" \
    "margin:auto;padding:1em}input{display:block;width:100%;box-sizing:border-box;" \
    "margin:.3em 0 1em;padding:.5em}</style></head><body>"

esp_err_t root_get_handler(httpd_req_t *req)
{
    static const char page[] =
        PAGE_HEAD
        "<h1>Hello, world!</h1><p>OpenHamRepeater100</p>"
        "<p><a href=\"/settings\">Settings</a></p></body></html>";

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
}

/* Make text safe to put inside an HTML attribute. */
std::string html_escape(std::string_view in)
{
    std::string out;
    out.reserve(in.size());
    for (const char c : in) {
        switch (c) {
        case '&':  out += "&amp;";  break;
        case '<':  out += "&lt;";   break;
        case '>':  out += "&gt;";   break;
        case '"':  out += "&quot;"; break;
        case '\'': out += "&#39;";  break;
        default:   out += c;
        }
    }
    return out;
}

esp_err_t settings_get_handler(httpd_req_t *req)
{
    const std::string ssid = cfg::store().get<std::string>(wifi::kSsid).value();
    const std::string page = std::string(PAGE_HEAD
        "<h1>Wi-Fi settings</h1><form method=\"post\" action=\"/settings\">"
        "<label>Network name (SSID)"
        "<input name=\"ssid\" required maxlength=\"32\" value=\"") +
        html_escape(ssid) +
        "\"></label><label>New password (leave blank to keep the current one)"
        "<input name=\"password\" type=\"password\" minlength=\"8\" maxlength=\"63\" "
        "autocomplete=\"new-password\"></label>"
        "<button type=\"submit\">Save</button></form>"
        "<p>Saving disconnects you from the access point.</p>"
        "<p><a href=\"/\">Home</a></p></body></html>";

    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page.data(), page.size());
}

/* Decode application/x-www-form-urlencoded text. */
std::optional<std::string> url_decode(std::string_view in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        if (in[i] == '%') {
            if (i + 2 >= in.size() || !isxdigit(static_cast<unsigned char>(in[i + 1])) ||
                !isxdigit(static_cast<unsigned char>(in[i + 2]))) {
                return std::nullopt;
            }
            const char hex[3] = {in[i + 1], in[i + 2], '\0'};
            const char c = static_cast<char>(strtol(hex, nullptr, 16));
            if (c == '\0') {
                return std::nullopt;
            }
            out += c;
            i += 2;
        } else {
            out += in[i] == '+' ? ' ' : in[i];
        }
    }
    return out;
}

/* One form field. Empty if it is missing, malformed or too long. */
std::optional<std::string> form_field(const std::string &body, const char *key, size_t max_length)
{
    char raw[wifi::kPasswordMaxLength * 3 + 1];    /* worst case: every byte as %XX */
    if (httpd_query_key_value(body.c_str(), key, raw, sizeof(raw)) != ESP_OK) {
        return std::nullopt;
    }
    std::optional<std::string> value = url_decode(raw);
    if (value && value->size() > max_length) {
        return std::nullopt;
    }
    return value;
}

esp_err_t settings_post_handler(httpd_req_t *req)
{
    if (req->content_len > kMaxBody) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too large");
    }

    std::string body(req->content_len, '\0');
    size_t received = 0;
    while (received < body.size()) {
        const int n = httpd_req_recv(req, body.data() + received, body.size() - received);
        if (n <= 0) {
            return ESP_FAIL;   /* closes the connection */
        }
        received += n;
    }

    const auto ssid = form_field(body, "ssid", wifi::kSsidMaxLength);
    const auto password = form_field(body, "password", wifi::kPasswordMaxLength);
    if (!ssid || !password) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid field");
    }

    /* Both are saved together. A blank password is left unchanged. */
    std::vector<cfg::Change> changes{{wifi::kSsid, *ssid}};
    if (!password->empty()) {
        changes.push_back({wifi::kPassword, *password});
    }
    if (const auto saved = cfg::store().apply(changes); !saved) {
        const httpd_err_code_t code = saved.error().code == ESP_ERR_INVALID_ARG
            ? HTTPD_400_BAD_REQUEST : HTTPD_500_INTERNAL_SERVER_ERROR;
        return httpd_resp_send_err(req, code, saved.error().message.c_str());
    }

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, PAGE_HEAD
        "<h1>Saved</h1><p>The access point is updating. Reconnect to it using "
        "the new details, then <a href=\"/\">reload</a>.</p></body></html>");
}

}  // namespace

esp_err_t start()
{
    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;

    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        return err;
    }

    static const httpd_uri_t routes[] = {
        { .uri = "/",         .method = HTTP_GET,  .handler = root_get_handler, .user_ctx = nullptr },
        { .uri = "/settings", .method = HTTP_GET,  .handler = settings_get_handler, .user_ctx = nullptr },
        { .uri = "/settings", .method = HTTP_POST, .handler = settings_post_handler, .user_ctx = nullptr },
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    ESP_LOGI(kTag, "Web server started");
    return ESP_OK;
}

}  // namespace web
