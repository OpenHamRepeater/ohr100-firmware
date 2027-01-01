/*
 * One task per enabled port. A manager task starts them as telnet.count grows;
 * each one stops itself when its slot is no longer wanted.
 */
#include <array>
#include <atomic>
#include <optional>

#include "config_cli.hpp"
#include "config_store.hpp"
#include "console.hpp"
#include "console_modes.hpp"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "sdkconfig.h"

namespace console {
namespace {

constexpr const char *kTag = "telnet";
constexpr int kSlots = CONFIG_TELNET_MAX_INTERFACES;
/* The web server, the captive DNS and one spare take the other 12. */
static_assert(CONFIG_LWIP_MAX_SOCKETS >= 12 + 2 * kSlots, "raise LWIP_MAX_SOCKETS");
constexpr const char *kCount = "telnet.count";
constexpr const char *kPort = "telnet.port";

/* The port range stays clear of the web server and cannot pass 65535. */
constexpr cfg::Item kItems[] = {
    {.key = "count", .type = cfg::Type::Int, .def_int = 0, .min = 0, .max = kSlots},
    {.key = "port", .type = cfg::Type::Int, .def_int = 2323, .min = 1024, .max = 65531},
};

struct Slot {
    std::optional<nexus::Nexus> nexus;
    std::atomic<bool> running{false};
};

std::array<Slot, kSlots> g_slots;
EndSession g_end_session;

int setting(const char *name)
{
    return cfg::store().get<int32_t>(name).value_or(0);
}

/* The port a slot should listen on, or 0 if it is not wanted. */
int wanted_port(int slot)
{
    return slot < setting(kCount) ? setting(kPort) + slot : 0;
}

int open_listener(int port)
{
    const int listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener < 0) {
        return -1;
    }
    const int yes = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    sockaddr_in local = {};
    local.sin_family = AF_INET;
    local.sin_port = htons(port);
    if (bind(listener, reinterpret_cast<sockaddr *>(&local), sizeof(local)) != 0 ||
        listen(listener, 1) != 0) {
        close(listener);
        return -1;
    }
    return listener;
}

bool send_all(int socket_fd, std::string_view data)
{
    while (!data.empty()) {
        const int sent = send(socket_fd, data.data(), data.size(), 0);
        if (sent <= 0) {
            return false;
        }
        data.remove_prefix(sent);
    }
    return true;
}

/* A login must never outlive its connection, so this waits for the lock. */
void forget(nexus::Nexus &nexus)
{
    while (!nexus.run_locked([&] {
        g_end_session(nexus.id());
        return nexus::CommandResult::success();
    }).ok()) {
    }
    cli_flag(nexus.id()) = false;
}

struct Connection {
    int fd;
    bool broken = false;
    TelnetFilter filter;
    Session session;

    Connection(int socket_fd, nexus::Nexus &nexus, ImportBackend &backend)
        : fd(socket_fd),
          session(nexus, cli_flag(nexus.id()), backend,
                  [this](std::string_view text) { write(text); }, false)
    {
    }
    ~Connection() { close(fd); }

    void write(std::string_view text)
    {
        std::string wire;
        for (const char c : text) {
            if (c == '\n') {
                wire += '\r';
            }
            wire += c;
        }
        broken = broken || !send_all(fd, wire);
    }

    /* false once the other end has gone. */
    bool receive()
    {
        char buffer[256];
        const int n = recv(fd, buffer, sizeof(buffer), 0);
        if (n <= 0) {
            return false;
        }
        std::string reply;
        const std::string typed = filter.filter({buffer, static_cast<size_t>(n)}, reply);
        broken = broken || !send_all(fd, reply);
        session.feed(typed);
        return !broken;
    }
};

void accept_client(int listener, std::optional<Connection> &client, nexus::Nexus &nexus,
                   ImportBackend &backend)
{
    const int fd = accept(listener, nullptr, nullptr);
    if (fd < 0) {
        return;
    }
    if (client) {
        send_all(fd, "ERR port in use\r\n");
        shutdown(fd, SHUT_RDWR);    /* send the FIN so the client sees the close */
        close(fd);
        return;
    }
    const timeval patience = {.tv_sec = 5, .tv_usec = 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &patience, sizeof(patience));
    const int yes = 1;      /* notice clients that vanish */
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &yes, sizeof(yes));
    forget(nexus);
    client.emplace(fd, nexus, backend);
    client->write(std::string("OpenHamRouter v") + esp_app_get_description()->version + "\n");
    client->session.start();
}

void serve(int slot, int port)
{
    nexus::Nexus &nexus = *g_slots[slot].nexus;
    const int listener = open_listener(port);
    if (listener < 0) {
        ESP_LOGE(kTag, "Cannot listen on port %d", port);
        vTaskDelay(pdMS_TO_TICKS(1000));
        return;
    }
    ESP_LOGI(kTag, "Interface %u on TCP port %d", nexus.id(), port);

    ConfigImport backend;
    std::optional<Connection> client;
    /* Checked often, so changed settings apply within a moment. */
    while (wanted_port(slot) == port) {
        if (client) {
            client->session.poll();
        }
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(listener, &ready);
        int highest = listener;
        if (client) {
            FD_SET(client->fd, &ready);
            highest = std::max(highest, client->fd);
        }
        timeval wait = {.tv_sec = 0, .tv_usec = 200 * 1000};
        if (select(highest + 1, &ready, nullptr, nullptr, &wait) <= 0) {
            continue;
        }
        if (client && FD_ISSET(client->fd, &ready) && !client->receive()) {
            client.reset();
            forget(nexus);
        }
        if (FD_ISSET(listener, &ready)) {
            accept_client(listener, client, nexus, backend);
        }
    }

    close(listener);
    if (client) {
        client.reset();
        forget(nexus);
    }
    ESP_LOGI(kTag, "Interface %u closed TCP port %d", nexus.id(), port);
}

void slot_task(void *argument)
{
    const int slot = static_cast<int>(reinterpret_cast<intptr_t>(argument));
    for (int port = wanted_port(slot); port != 0; port = wanted_port(slot)) {
        serve(slot, port);
    }
    g_slots[slot].running = false;
    vTaskDelete(nullptr);
}

void manager_task(void *)
{
    while (true) {
        for (int slot = 0; slot < setting(kCount) && slot < kSlots; slot++) {
            if (g_slots[slot].running.exchange(true)) {
                continue;
            }
            if (xTaskCreate(slot_task, "telnet", 8192,
                            reinterpret_cast<void *>(static_cast<intptr_t>(slot)), 4,
                            nullptr) != pdPASS) {
                ESP_LOGE(kTag, "No memory for port %d", slot);
                g_slots[slot].running = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

}  // namespace

void add_telnet_settings()
{
    ESP_ERROR_CHECK(cfg::store().add_module({.name = "telnet", .items = kItems}));
}

esp_err_t start_telnet(const nexus::CommandRegistry &registry, nexus::ExecutionLock &lock,
                       nexus::Authorizer &authorizer, EndSession end_session)
{
    g_end_session = std::move(end_session);
    for (int slot = 0; slot < kSlots; slot++) {
        g_slots[slot].nexus.emplace(
            static_cast<nexus::InterfaceId>(nexus::kFirstTelnetInterface + slot), registry,
            lock, authorizer);
    }
    return xTaskCreate(manager_task, "telnet_mgr", 4096, nullptr, 4, nullptr) == pdPASS
               ? ESP_OK
               : ESP_ERR_NO_MEM;
}

}  // namespace console
