#include "web_server.hpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>

#include "config_store.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "network.hpp"

namespace web {
namespace {

constexpr const char *kTag = "web";
constexpr size_t kMaxBody = 511;

#define PAGE_HEAD \
    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">" \
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">" \
    "<title>OHR100</title><style>body{font-family:sans-serif;max-width:24em;" \
    "margin:auto;padding:1em}input{display:block;width:100%;box-sizing:border-box;" \
    "margin:.3em 0 1em;padding:.5em}select{display:block;width:100%;" \
    "margin:.3em 0 1em;padding:.5em}a.button,button{display:block;width:100%;" \
    "box-sizing:border-box;margin:1em 0;padding:.8em;text-align:center}" \
    "</style></head><body>"
#define PAGE_END "</body></html>"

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

std::string ap_ip_text()
{
    esp_ip4_addr_t address = {};
    address.addr = net::ap_address();
    char text[16];
    return esp_ip4addr_ntoa(&address, text, sizeof(text));
}

/* Whether the request arrived through our access point. */
bool via_access_point(httpd_req_t *req)
{
    sockaddr_storage local = {};
    socklen_t len = sizeof(local);
    if (getsockname(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr *>(&local), &len) != 0) {
        return false;
    }
    uint32_t address = 0;
    if (local.ss_family == AF_INET) {
        address = reinterpret_cast<sockaddr_in *>(&local)->sin_addr.s_addr;
    } else if (local.ss_family == AF_INET6) {
        /* An IPv4 client on an IPv6 socket: the address is the last 4 bytes. */
        const auto *v6 = reinterpret_cast<sockaddr_in6 *>(&local);
        std::memcpy(&address, reinterpret_cast<const uint8_t *>(&v6->sin6_addr) + 12, 4);
    }
    return address == net::ap_address();
}

std::string header(httpd_req_t *req, const char *name)
{
    char value[128];
    if (httpd_req_get_hdr_value_str(req, name, value, sizeof(value)) != ESP_OK) {
        return {};
    }
    return value;
}

/* A phone checking for internet access asks for some other site's name. */
bool is_captive_probe(httpd_req_t *req)
{
    return via_access_point(req) && header(req, "Host") != ap_ip_text();
}

esp_err_t redirect_to_portal(httpd_req_t *req)
{
    const std::string location = "http://" + ap_ip_text() + "/portal";
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location.c_str());
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "Redirecting to the portal");
}

esp_err_t not_found_handler(httpd_req_t *req, httpd_err_code_t error)
{
    if (via_access_point(req)) {
        return redirect_to_portal(req);
    }
    return httpd_resp_send_err(req, error, nullptr);
}

esp_err_t send_page(httpd_req_t *req, const std::string &body)
{
    const std::string page = PAGE_HEAD + body + PAGE_END;
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, page.data(), page.size());
}

esp_err_t root_get_handler(httpd_req_t *req)
{
    if (is_captive_probe(req)) {
        return redirect_to_portal(req);
    }
    const net::Status status = net::status();
    std::string body = "<h1>OpenHamRepeater100</h1><p>" + status.ap_ssid + "</p><p>";
    body += status.ip.empty() ? std::string("Not connected to a network.")
                              : "Network address: " + status.ip;
    body += "</p><p><a href=\"/wifi\">Join Wi-Fi</a></p>"
            "<p><a href=\"/settings\">Settings</a></p>";
    return send_page(req, body);
}

esp_err_t portal_get_handler(httpd_req_t *req)
{
    return send_page(req,
        "<h1>OpenHamRepeater100</h1>"
        "<a class=\"button\" href=\"/wifi\">Join Wi-Fi</a>"
        "<a class=\"button\" href=\"/\">Go to web UI</a>");
}

net::ApMode ap_mode()
{
    return static_cast<net::ApMode>(cfg::store().get<int32_t>(net::kApMode).value());
}

esp_err_t wifi_get_handler(httpd_req_t *req)
{
    const std::string ssid = cfg::store().get<std::string>(net::kSsid).value();
    std::string body =
        "<h1>Join Wi-Fi</h1><form method=\"post\" action=\"/wifi\">"
        "<label>Network name (SSID)<input name=\"ssid\" required maxlength=\"32\" value=\"" +
        html_escape(ssid) +
        "\"></label><label>Password (leave blank for an open network)"
        "<input name=\"password\" type=\"password\" maxlength=\"64\" "
        "autocomplete=\"off\"></label><button type=\"submit\">Join</button></form>";
    if (!ssid.empty()) {
        body += "<form method=\"post\" action=\"/wifi\">"
                "<input type=\"hidden\" name=\"ssid\" value=\"\">"
                "<input type=\"hidden\" name=\"password\" value=\"\">"
                "<button type=\"submit\">Forget this network</button></form>";
    }
    body += "<p><a href=\"/\">Home</a></p>";
    return send_page(req, body);
}

const char *mode_option(net::ApMode mode)
{
    switch (mode) {
    case net::ApMode::Never:         return "Never on";
    case net::ApMode::Always:        return "Always on (does not join networks)";
    case net::ApMode::FallbackTimed: return "On when not connected, for 30 minutes";
    case net::ApMode::Fallback:      return "On when not connected";
    }
    return "";
}

esp_err_t settings_get_handler(httpd_req_t *req)
{
    std::string body =
        "<h1>Settings</h1><form method=\"post\" action=\"/settings\">"
        "<label>Access point<select name=\"ap_mode\">";
    for (int i = 0; i <= 3; i++) {
        const auto mode = static_cast<net::ApMode>(i);
        body += "<option value=\"" + std::to_string(i) + "\"";
        body += mode == ap_mode() ? " selected>" : ">";
        body += mode_option(mode);
        body += "</option>";
    }
    body += "</select></label><label>New access point password (blank keeps the current one)"
            "<input name=\"ap_password\" type=\"password\" minlength=\"8\" maxlength=\"63\" "
            "autocomplete=\"new-password\"></label><button type=\"submit\">Save</button></form>"
            "<p>With the access point never on, a failed network connection can only be "
            "fixed over serial.</p><p><a href=\"/\">Home</a></p>";
    return send_page(req, body);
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
    char raw[net::kHexKeyLength * 3 + 1];    /* worst case: every byte as %XX */
    if (httpd_query_key_value(body.c_str(), key, raw, sizeof(raw)) != ESP_OK) {
        return std::nullopt;
    }
    std::optional<std::string> value = url_decode(raw);
    if (value && value->size() > max_length) {
        return std::nullopt;
    }
    return value;
}

/* Read a form posted from one of our own pages. On failure the error has
 * already been sent. */
std::optional<std::string> read_form(httpd_req_t *req)
{
    /* Stop other web sites from submitting our forms through the browser. */
    const std::string origin = header(req, "Origin");
    if (!origin.empty() && origin != "http://" + header(req, "Host")) {
        httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, "Cross-site request refused");
        return std::nullopt;
    }
    if (req->content_len > kMaxBody) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Request too large");
        return std::nullopt;
    }

    std::string body(req->content_len, '\0');
    size_t received = 0;
    while (received < body.size()) {
        const int n = httpd_req_recv(req, body.data() + received, body.size() - received);
        if (n <= 0) {
            return std::nullopt;
        }
        received += n;
    }
    return body;
}

esp_err_t bad_field(httpd_req_t *req)
{
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid field");
}

esp_err_t send_save_error(httpd_req_t *req, const cfg::Error &error)
{
    const httpd_err_code_t code = error.code == ESP_ERR_INVALID_ARG
        ? HTTPD_400_BAD_REQUEST : HTTPD_500_INTERNAL_SERVER_ERROR;
    return httpd_resp_send_err(req, code, error.message.c_str());
}

esp_err_t wifi_post_handler(httpd_req_t *req)
{
    const auto body = read_form(req);
    if (!body) {
        return ESP_FAIL;    /* closes the connection */
    }
    const auto ssid = form_field(*body, "ssid", net::kSsidMaxLength);
    const auto password = form_field(*body, "password", net::kHexKeyLength);
    if (!ssid || !password) {
        return bad_field(req);
    }
    const auto saved = cfg::store().apply({{net::kSsid, *ssid}, {net::kPassword, *password}});
    if (!saved) {
        return send_save_error(req, saved.error());
    }

    if (ssid->empty()) {
        return send_page(req, "<h1>Network forgotten</h1>");
    }
    if (ap_mode() == net::ApMode::Always) {
        return send_page(req, "<h1>Saved</h1><p>The access point is set to always on, so the "
                              "network will not be joined. <a href=\"/settings\">Change that</a>."
                              "</p>");
    }
    return send_page(req,
        "<h1>Joining " + html_escape(*ssid) + "</h1><p>The access point will turn off. "
        "Look for " + net::status().ap_ssid + " in your router's device list to find the "
        "address. If it cannot connect, the access point returns in about 30 seconds"
        + (ap_mode() == net::ApMode::Never ? ", unless it is set to never on." : ".") + "</p>");
}

esp_err_t settings_post_handler(httpd_req_t *req)
{
    const auto body = read_form(req);
    if (!body) {
        return ESP_FAIL;
    }
    const auto mode = form_field(*body, "ap_mode", 1);
    const auto password = form_field(*body, "ap_password", net::kPasswordMaxLength);
    if (!mode || mode->size() != 1 || (*mode)[0] < '0' || (*mode)[0] > '3' || !password) {
        return bad_field(req);
    }

    std::vector<cfg::Change> changes{{net::kApMode, int32_t{(*mode)[0] - '0'}}};
    if (!password->empty()) {
        changes.push_back({net::kApPassword, *password});
    }
    if (const auto saved = cfg::store().apply(changes); !saved) {
        return send_save_error(req, saved.error());
    }
    return send_page(req, "<h1>Saved</h1><p>You may need to reconnect. "
                          "<a href=\"/\">Home</a></p>");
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
        { .uri = "/portal",   .method = HTTP_GET,  .handler = portal_get_handler, .user_ctx = nullptr },
        { .uri = "/wifi",     .method = HTTP_GET,  .handler = wifi_get_handler, .user_ctx = nullptr },
        { .uri = "/wifi",     .method = HTTP_POST, .handler = wifi_post_handler, .user_ctx = nullptr },
        { .uri = "/settings", .method = HTTP_GET,  .handler = settings_get_handler, .user_ctx = nullptr },
        { .uri = "/settings", .method = HTTP_POST, .handler = settings_post_handler, .user_ctx = nullptr },
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        err = httpd_register_uri_handler(server, &routes[i]);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, not_found_handler);
    if (err != ESP_OK) {
        return err;
    }
    ESP_LOGI(kTag, "Web server started");
    return ESP_OK;
}

}  // namespace web
