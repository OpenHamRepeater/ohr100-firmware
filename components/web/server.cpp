/* The web server: static files from www/, the REST API and the captive portal. */
#include "web_server.hpp"

#include <cstring>
#include <string>
#include <string_view>

#include "api.hpp"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "network.hpp"

/* A file from www/, built into the firmware. */
#define WEB_FILE(symbol) \
    extern const char symbol##_start[] asm("_binary_" #symbol "_start"); \
    extern const char symbol##_end[] asm("_binary_" #symbol "_end")

WEB_FILE(index_html);
WEB_FILE(login_html);
WEB_FILE(portal_html);
WEB_FILE(wifi_html);
WEB_FILE(settings_html);
WEB_FILE(style_css);
WEB_FILE(app_js);

namespace web {
namespace {

constexpr const char *kTag = "web";

struct File {
    std::string_view path;
    const char *type;
    const char *start, *end;
};

#define HTML "text/html; charset=utf-8"
const File kFiles[] = {
    {"/", HTML, index_html_start, index_html_end},
    {"/login", HTML, login_html_start, login_html_end},
    {"/portal", HTML, portal_html_start, portal_html_end},
    {"/wifi", HTML, wifi_html_start, wifi_html_end},
    {"/settings", HTML, settings_html_start, settings_html_end},
    {"/style.css", "text/css", style_css_start, style_css_end},
    {"/app.js", "text/javascript", app_js_start, app_js_end},
};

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

esp_err_t file_handler(httpd_req_t *req)
{
    std::string_view path = req->uri;
    path = path.substr(0, path.find('?'));
    if (path.starts_with("/api/")) {
        return send_error(req, "404 Not Found", "No such endpoint");
    }
    if (is_captive_probe(req)) {
        return redirect_to_portal(req);
    }
    for (const File &file : kFiles) {
        if (file.path == path) {
            httpd_resp_set_type(req, file.type);
            /* The files change with the firmware. */
            httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
            return httpd_resp_send(req, file.start, file.end - file.start);
        }
    }
    if (via_access_point(req)) {
        return redirect_to_portal(req);
    }
    return httpd_resp_send_404(req);
}

}  // namespace

esp_err_t start(auth::Auth &users, nexus::ExecutionLock &lock)
{
    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.stack_size = 8192;   /* JSON import and NVS writes */

    esp_err_t err = httpd_start(&server, &config);
    if (err == ESP_OK) {
        err = register_api(server, users, lock);
    }
    if (err == ESP_OK) {
        /* Last, so it only gets what the API did not match. */
        const httpd_uri_t files = {
            .uri = "/*", .method = HTTP_GET, .handler = file_handler, .user_ctx = nullptr};
        err = httpd_register_uri_handler(server, &files);
    }
    if (err == ESP_OK) {
        ESP_LOGI(kTag, "Web server started");
    }
    return err;
}

}  // namespace web
