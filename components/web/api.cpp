#include "api.hpp"

#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "auth_check.hpp"
#include "cJSON.h"
#include "command_types.hpp"
#include "config_store.hpp"
#include "esp_app_desc.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "nexus.hpp"
#include "network.hpp"
#include "radio.hpp"

namespace web {
namespace {

constexpr size_t kMaxBody = 24576;   /* room for every user */

using Json = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;
using Handler = esp_err_t (*)(httpd_req_t *);

auth::Auth *g_users;
nexus::ExecutionLock *g_lock;
LoginLimiter g_limiter;     /* only the server's task uses it */

/* Holds the execution lock, which Auth and writes need. */
class Locked {
public:
    Locked() : held_(g_lock->try_lock_for(nexus::kDefaultBusyTimeout)) {}
    ~Locked()
    {
        if (held_) {
            g_lock->unlock();
        }
    }
    Locked(const Locked &) = delete;
    explicit operator bool() const { return held_; }

private:
    const bool held_;
};

uint32_t client_address(httpd_req_t *req)
{
    sockaddr_storage peer = {};
    socklen_t len = sizeof(peer);
    if (getpeername(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr *>(&peer), &len) != 0) {
        return 0;
    }
    if (peer.ss_family == AF_INET) {
        return reinterpret_cast<sockaddr_in *>(&peer)->sin_addr.s_addr;
    }
    /* An IPv4 client on an IPv6 socket: the address is the last 4 bytes. */
    uint32_t address = 0;
    const auto *v6 = reinterpret_cast<sockaddr_in6 *>(&peer);
    std::memcpy(&address, reinterpret_cast<const uint8_t *>(&v6->sin6_addr) + 12, 4);
    return address;
}

/* Every API request passes through here. Sends the refusal and returns false
 * unless the request has a user's name and password, and that user has the
 * permission. */
bool authorize(httpd_req_t *req, nexus::CommandId permission)
{
    const auto unauthorized = [req] {
        httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"OHR100\"");
        send_error(req, "401 Unauthorized", "Wrong or missing username or password");
        return false;
    };

    char header[160] = "";
    if (httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) != ESP_OK) {
        return unauthorized();
    }
    const auto credentials = parse_basic(header);
    if (!credentials) {
        return unauthorized();
    }

    const uint32_t client = client_address(req);
    const std::chrono::milliseconds now(esp_timer_get_time() / 1000);
    if (const auto wait = g_limiter.wait(client, now); wait.count() > 0) {
        const std::string seconds = std::to_string(wait.count());
        httpd_resp_set_hdr(req, "Retry-After", seconds.c_str());
        const std::string message = "Too many attempts. Try again in " + seconds + " seconds";
        send_error(req, "429 Too Many Requests", message.c_str());
        return false;
    }

    std::optional<auth::UserId> user;
    bool allowed = false;
    bool busy = false;
    {
        const Locked locked;    /* released before anything is sent */
        busy = !locked;
        if (locked) {
            user = g_users->verify(credentials->name, credentials->password);
            allowed = user && g_users->has_permission(*user, permission);
        }
    }
    if (busy) {
        send_error(req, "503 Service Unavailable", "Busy, try again");
        return false;
    }
    if (!user) {
        g_limiter.failed(client, now);
        return unauthorized();
    }
    g_limiter.succeeded(client);
    if (!allowed) {
        send_error(req, "403 Forbidden", "Your account is not allowed to do this");
        return false;
    }
    return true;
}

template <Handler handler, nexus::CommandId permission>
esp_err_t protect(httpd_req_t *req)
{
    return authorize(req, permission) ? handler(req) : ESP_OK;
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

/* Includes passwords, other than users'. */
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

    const Locked locked;    /* a write must not overlap commands */
    if (!locked) {
        return send_error(req, "503 Service Unavailable", "Busy, try again");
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

esp_err_t register_api(httpd_handle_t server, auth::Auth &users, nexus::ExecutionLock &lock)
{
    g_users = &users;
    g_lock = &lock;
    constexpr auto kRead = nexus::permission::kRestRead;
    constexpr auto kWrite = nexus::permission::kRestWrite;

    const httpd_uri_t routes[] = {
        {.uri = "/api/v1/status", .method = HTTP_GET,
         .handler = protect<get_status, kRead>, .user_ctx = nullptr},
        {.uri = "/api/v1/wifi/scan", .method = HTTP_GET,
         .handler = protect<get_wifi_scan, kRead>, .user_ctx = nullptr},
        {.uri = "/api/v1/config", .method = HTTP_GET,
         .handler = protect<get_config, kRead>, .user_ctx = nullptr},
        {.uri = "/api/v1/config", .method = HTTP_PATCH,
         .handler = protect<patch_config, kWrite>, .user_ctx = nullptr},
        {.uri = "/api/v1/config/*", .method = HTTP_GET,
         .handler = protect<get_module, kRead>, .user_ctx = nullptr},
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
